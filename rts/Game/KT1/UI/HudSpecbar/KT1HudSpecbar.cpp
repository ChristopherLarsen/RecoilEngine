/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the observer and replay bar (code/LuaUI/Widgets/hud_specbar.lua).
// Event "setup", length|nil, range, speed(-range)...speed(range): the demo's length (frontend/lib/demo.lua reads the file)
// and the slider's speeds (gamedata/rpl_values), once after the document opens.

#include "Game/KT1/Core/HudSpecbar/Replay.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/ReplayMark/ReplayEvents.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <utility>

namespace KT1 {
namespace {

namespace B = Core::HudSpecbar;
namespace M = HudMatch;
using Core::HudKit::Esc;
using Core::HudKit::Fmt;
using HudKit::Class;
using HudKit::Text;

constexpr char NAME[] = "HudSpecbar";
constexpr float REFRESH = 0.25f;          // DESIGN: seconds, as the Lua
constexpr float DEMO_END = 1.5f;          // DESIGN: seconds before the length that count as its end
constexpr char EVERYONE[] = "Everyone";
constexpr float REACH = 6.0f;             // DESIGN: pixels above and below a bar that still catch the mouse

std::string Percent(float part) { return HudKit::Number(100.0f * part, "%.2f") + "%"; }   // DESIGN: percent

class HudSpecbar final: public HudKit::Panel {
public:
	HudSpecbar(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_specbar.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-38, {   // DESIGN: the widget's layer
			{"api", "hudSpecbar.Step", "step"},
			{"api", "hudSpecbar.Refresh", "refresh"},
			{"api", "hudSpecbar.Seek", "seek"},
			{"on", "hidden", "hidden"},
			{"callin", "MousePress", "press"},
			{"callin", "MouseMove", "move"},
			{"callin", "MouseRelease", "letgo"},
			{"callin", "AddConsoleLine", "line"},
			{"take", "specbar"},
		}};
	}
	void Attach() override {
		const auto on = [this](const char* id, std::function<void()> fn) {
			OnClick(id, [this, fn = std::move(fn)] {
				fn();
				since = REFRESH;
			});
		};
		// OBS-13: the army name opens a list of every army plus Observer (B::ViewChoices); the prev/next ring stays only
		// behind hudSpecbar.Step for keys. The list is our own element: the bar's RML has no place for it.
		on("sv-prev", [this] { Step(-1); });
		on("sv-next", [this] { Step(1); });
		on("sv-army", [this] { listOpen = M::Spectating() && !listOpen; });
		if (HudKit::El("sv-list") == nullptr) {
			auto* doc = HudKit::Document();
			auto list = doc->CreateElement("div");
			list->SetId("sv-list");
			list->SetClass("panel", true);
			list->SetClass("hidden", true);
			list->SetAttribute("style", "position: absolute; width: 170dp; max-height: 60%; overflow-y: auto; padding: 4dp;"
				" pointer-events: auto; z-index: 30; background-color: #101920f5;");   // DESIGN: the list's box
			doc->AppendChild(std::move(list));
		}
		listOpen = false;
		listDrawn.clear();
		on("sv-full", [] {
			if (!M::Spectating()) return;
			Look(M::FullView() ? M::MyTeam() : -1);
		});
		on("sv-slower", [] { SetSpeed(B::StepSpeed(B::StepIndex(M::WantedSpeed()) - 1)); });
		on("sv-faster", [] { SetSpeed(B::StepSpeed(B::StepIndex(M::WantedSpeed()) + 1)); });
		on("sv-pause", [this] {
			if (Finished()) Call("WG.feGame.RestartReplay");
			else Command("pause");
		});
		on("sv-skip", [this] { Seek(M::Seconds() + B::SKIP_SECONDS); });
		on("sv-later", [] { B::HowFar().later = !B::HowFar().later; });
		watchDrawn.clear();
		cardDrawn.clear();
		// Bulkhead's time line answers the pointer (its card), so the document takes the press and the widgets' never comes.
		// The glass one lets the pointer through: there these never fire.
		const auto x = [](const Rml::Dictionary& e) { return Rml::Get(e, "mouse_x", 0.0f); };
		On("sv-tl", "mousedown", [this, x](const Rml::Dictionary& e) {
			if (Rml::Get(e, "button", -1) == 0) Press(x(e), HudKit::ViewSize().height - Rml::Get(e, "mouse_y", 0.0f), 1);   // DESIGN: the left button, here and in Press
		});
		On("sv-tl", "drag", [this, x](const Rml::Dictionary& e) { Move(x(e)); });
		On("sv-tl", "dragend", [this, x](const Rml::Dictionary& e) { Release(x(e)); });
		On("sv-tl", "mouseup", [this, x](const Rml::Dictionary& e) { Release(x(e)); });   // a press without a move
		if (!M::Replay()) return;
		markFile = M::LocalReplay();
		marks.Load(M::Config("KardashevReplayMarks"), markFile);
		B::WhoLeads().Watch(markFile);
		B::HowFar().Watch(markFile);
		if (HudKit::El("tape") != nullptr) ReplayEvents::Load(marks, markFile);   // the glass bar cannot hide them
		const auto seek = M::Config("KardashevReplaySeek");   // a seek handed over by a restart
		if (seek.empty()) return;
		M::SetConfig("KardashevReplaySeek", "");
		const auto handedSpeed = M::Config("KardashevReplaySpeed");   // the speed the user had before the restart
		M::SetConfig("KardashevReplaySpeed", "");
		if (markFile.empty() || M::Config("KardashevReplayPath") != markFile) return;
		int target = 0, pause = 0;
		if (std::sscanf(seek.c_str(), "%d;%1d", &target, &pause) == 2) {   // DESIGN: argument place or text format
			const float speed = std::atof(handedSpeed.c_str());
			StartSeek(static_cast<float>(target), pause == 1, speed > 0.0f ? speed : M::WantedSpeed());
		}
	}
	void Taken() override {
		drawnMarks.reset();
		Refresh();
	}

	void Update(float dt) override {
		if (const auto request = B::PendingSeek(); request && M::Replay() && M::Frame() > 0) {
			B::PendingSeek().reset();
			Jump(request->seconds, request->pause);
		}
		fast.Settle(M::WantedSpeed());
		if (jumpTo) Seek(static_cast<float>(*std::exchange(jumpTo, std::nullopt)));   // not inside the click: a restart closes the page
		if (fast.Active() && M::Frame() > 0) Seeking();
		if (M::Frame() != lastFrame) {
			lastFrame = M::Frame();
			stalled = 0.0f;
		} else stalled += dt;
		FollowSelection();
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		Refresh();
	}

	int Event(const std::string& name) override {
		if (name == "setup") Setup();
		else if (name == "press") {
			lua_pushboolean(L, Press(ArgNumber(0), ArgNumber(1), static_cast<int>(ArgNumber(2))));   // DESIGN: argument place or text format
			return 1;
		} else if (name == "move") Move(ArgNumber(0));
		else if (name == "release") Release(ArgNumber(0));
		else if (name == "letgo") {
			Release(ArgNumber(0));
			lua_pushboolean(L, false);
			return 1;
		} else if (name == "line") demoEnded = demoEnded || B::EndNotice(ArgString(0));
		else if (name == "hidden") since = REFRESH;
		else if (name == "step") Step(static_cast<int>(ArgNumber(0)));
		else if (name == "seek") Seek(ArgNumber(0));
		else if (name == "refresh") Refresh();
		return 0;
	}

private:
	static void SetSpeed(float s) {
		const auto speed = HudKit::Number(s, "%.14g");   // tostring of the number, as the Lua's ".."
		for (const auto& command: {std::string("setmaxspeed 20"), "setminspeed " + speed, "setmaxspeed " + speed,
			std::string("setminspeed 0.1"), std::string("setmaxspeed 20")}) Command(command);
	}
	void SetSliderSpeed(int pos) { SetSpeed(std::clamp(slider.Speed(pos), B::ENGINE_FLOOR, slider.Highest())); }

	void Setup() {
		length.reset();
		if (!ArgNil(0)) length = ArgNumber(0);
		slider.range = static_cast<int>(ArgNumber(1));
		slider.speeds.clear();
		for (int i = 0; i <= 2 * slider.range; ++i) slider.speeds.push_back(ArgNumber(2 + i));   // DESIGN: argument place or text format
		drawnMarks.reset();
	}

	// In a replay the engine reports neither the demo's pause nor GamePaused: it counts as paused when the frame stands still.
	bool IsPaused() const { return M::Replay() ? demoEnded || stalled >= B::STALL : M::Paused(); }
	bool Finished() const {
		return M::Replay() && (demoEnded || (length && stalled >= B::STALL && M::Seconds() >= *length - DEMO_END));
	}

	static void Look(int target) {        // a view picked by hand
		B::ObserverView().Picked();
		for (const auto& command: B::ViewCommands(target)) Command(command);
		M::ClearSelection();
	}
	// local only: the view and the selection of this machine; an observer's selection gives no orders and is not sent as one
	void FollowSelection() {
		if (!M::Spectating()) return;
		const auto selection = M::Selection();
		if (selection.empty() && !B::ObserverView().followed) return;
		std::vector<B::SelectionView::Unit> units;
		const auto armies = M::Armies();
		for (const int id: selection) {
			B::SelectionView::Unit unit{id, HudUnits::TeamOf(id), -1};
			for (const auto& army: armies) if (army.team == unit.team && !army.gaia) unit.ally = army.allyTeam;
			units.push_back(unit);
		}
		const auto turn = B::ObserverView().Step(units, M::MyTeam(), M::MyAllyTeam(), M::FullView());
		if (turn.keep) HudUnits::Select(L, *turn.keep);
		if (!turn.view) return;
		for (const auto& command: B::ViewCommands(*turn.view)) Command(command);
		since = REFRESH;
	}
	void Pick(int target) {
		listOpen = false;
		if (!M::Spectating()) return;
		Look(target);
		since = REFRESH;
	}
	void DrawList() {
		auto* list = HudKit::El("sv-list");
		if (list == nullptr) return;
		const bool open = listOpen && M::Spectating() && !hidden;
		list->SetClass("hidden", !open);
		if (!open) return;
		std::vector<std::pair<int, std::string>> armies;
		for (const auto& army: M::Armies()) if (!army.gaia) armies.emplace_back(army.team, army.name);
		const auto choices = B::ViewChoices(armies, M::MyTeam(), M::FullView());
		std::string rml;
		for (size_t i = 0; i < choices.size(); ++i)
			rml += Fmt("<div class=\"sbar-btn sv-pick%s\" id=\"sv-pick%d\" style=\"display: block;\">%s</div>", choices[i].current ? " on" : "",
				static_cast<int>(i), Esc(choices[i].label).c_str());
		if (const auto at = HudKit::PanelRect("sv-army"); at && HudKit::Document() != nullptr) {   // GL pixels, from the bottom
			list->SetProperty("left", HudKit::Number(at->x, "%.0f") + "px");
			list->SetProperty("top", HudKit::Number(HudKit::Document()->GetClientHeight() - at->y, "%.0f") + "px");
		}
		if (rml == listDrawn) return;
		listDrawn = rml;
		list->SetInnerRML(rml);
		for (size_t i = 0; i < choices.size(); ++i) OnClick("sv-pick" + std::to_string(i), [this, target = choices[i].target] { Pick(target); });
	}

	// Bulkhead's bar at the top: whose match is watched, and under the mouse the menu "Watch as"
	void DrawWatch() {
		if (HudKit::El("rh-eyes") == nullptr) return;
		const bool all = M::FullView();
		const auto viewed = M::Army(M::MyTeam());
		const auto colour = [](const HudArmy& army) { return Fmt("#%02x%02x%02x", army.rgb[0], army.rgb[1], army.rgb[2]); };
		Text("rh-who", all || !viewed ? std::string(EVERYONE) : Esc(viewed->name));
		if (auto* line = HudKit::El("rh-line")) HudKit::Style(*line, "background-color", all || !viewed ? std::string("#ffffff") : colour(*viewed));

		std::vector<HudArmy> armies;
		std::vector<int> allies;
		for (auto& army: M::Armies()) {
			if (army.gaia) continue;
			allies.push_back(army.allyTeam);
			armies.push_back(std::move(army));
		}
		const auto button = [](const std::string& id, bool on, const std::string& chip, const std::string& name, const char* note) {
			return Fmt("<div class=\"rh-pick%s\" id=\"%s\"><div class=\"rh-chip\" style=\"background-color: %s;\"></div><span class=\"rh-name\">%s</span><span class=\"rh-note\">%s</span></div>",
				on ? " on" : "", id.c_str(), chip.c_str(), name.c_str(), note);
		};
		std::string rml = button("rh-all", all, "#ffffff", EVERYONE, "Sees the whole map") + "<div id=\"rh-two\">";
		for (const auto& column: B::WatchColumns(allies)) {
			rml += "<div class=\"rh-col\">";
			for (const size_t i: column) {
				const auto& army = armies[i];
				rml += button("rh-pick" + std::to_string(army.team), !all && viewed && viewed->team == army.team, colour(army), Esc(army.name), army.dead ? "Defeated" : "");
			}
			rml += "</div>";
		}
		rml += "</div>";
		if (rml == watchDrawn) return;
		watchDrawn = rml;
		Text("rh-list", rml);
		OnClick("rh-all", [this] { Pick(-1); });
		for (const auto& army: armies) OnClick("rh-pick" + std::to_string(army.team), [this, team = army.team] { Pick(team); });
	}

	void Step(int d) {
		if (!M::Spectating()) return;
		std::vector<int> armies;
		for (const auto& army: M::Armies()) if (!army.gaia) armies.push_back(army.team);
		Look(B::NextView(armies, M::MyTeam(), M::FullView(), d));
		since = REFRESH;
	}

	void StartSeek(float target, bool pause, float userSpeed) { fast.Begin(target, pause, userSpeed); }
	// every jump (Skip, timeline, marker, /to-tick): forward fast-forwards now, backward restarts the replay with it handed over
	void Seek(float to) {
		const float target = std::max(0.0f, length ? std::min(*length, std::floor(to)) : std::floor(to));
		Jump(target, fast.PauseFor(M::ReplayPaused()));
	}
	void Jump(float target, bool pause) {
		if (!M::Replay()) return;
		// frames run on after the demo's end: the place in the replay is its end then, and nothing lies ahead
		const float now = demoEnded && length ? std::min(M::Seconds(), *length) : M::Seconds();
		if (demoEnded && target >= now) return;
		const float speed = fast.UserSpeed(M::WantedSpeed());
		LOG("[REPLAYBAR] seek from %.1f to %d s (%s)", now, static_cast<int>(target), target >= now ? "forward" : "restart");
		if (target >= now) {
			// the fast-forward runs the game: unpause, pause again there. Not IsPaused(): it lags by STALL and by a frame
			if (M::ReplayPaused()) Command("pause");
			StartSeek(target, pause, speed);
		} else {
			if (B::Startable(M::LocalReplay())) {   // else the restart is refused: a running jump goes on
				fast = {};
				M::SetConfig("KardashevReplaySpeed", HudKit::Number(speed, "%.14g"));
			}
			Call("WG.feGame.RestartReplay", {target, pause});
		}
	}
	void Seeking() {
		const float now = M::Seconds();
		const float target = fast.Target();   // Step forgets it on arrival
		switch (fast.Step(now, demoEnded)) {
			case B::FastForward::Act::Accelerate:
				for (const auto& command: B::FastForward::SpeedCommands(B::FAST_SPEED)) Command(command);
				break;
			case B::FastForward::Act::Arrive:
				LOG("[REPLAYBAR] seek reached %.1f s (target %d)%s", now, static_cast<int>(target), fast.PauseAtEnd() ? ", pausing" : "");
				Resume(fast.UserSpeed(), fast.PauseAtEnd());
				break;
			case B::FastForward::Act::Abort:
				Resume(fast.UserSpeed(), false);
				break;
			default:
				break;
		}
	}
	void Resume(float speed, bool pause) {
		for (const auto& command: B::FastForward::SpeedCommands(speed)) Command(command);
		if (pause && !M::ReplayPaused()) Command("pause");   // the user may have paused during the jump
	}

	void ScanMarks() {
		if (ReplayEvents::Scan(marks, deadSeen) && !markFile.empty()) M::SetConfig("KardashevReplayMarks", marks.Saved(markFile));
	}
	void DrawMarks() {
		if (!length || *length <= 0.0f) return;
		// Bulkhead's bar shows what comes later only when asked for; the glass one has no switch and shows all it knows
		const bool bulkhead = HudKit::El("tape") != nullptr;
		const float until = bulkhead ? B::HowFar().Until() : B::Marks::EVER;
		const auto shown = marks.Until(until);
		if (bulkhead) DrawCard(shown);
		if (drawnMarks == shown.size()) return;
		auto* timeline = HudKit::El("sv-tl");
		if (timeline == nullptr) return;
		drawnMarks = shown.size();
		// Bulkhead (the mock-up): a mark has its player's colour
		timeline->SetInnerRML(bulkhead ? marks.Rml(*length, Colour, until) : marks.Rml(*length));
	}
	static std::string Colour(int team) {
		const auto army = M::Army(team);
		return army ? Fmt("#%02x%02x%02x", army->rgb[0], army->rgb[1], army->rgb[2]) : std::string();
	}
	// the card over the time line: who was ahead, the last events shown (a click goes there), the switch for later ones
	void DrawCard(const std::vector<B::Mark>& shown) {
		constexpr size_t LINES = 4;           // DESIGN (the plan)
		const auto& far = B::HowFar();
		Class("sv-later", "on", far.later);
		const size_t first = shown.size() > LINES ? shown.size() - LINES : 0;
		std::string rml = B::WhoLeads().Rml();
		for (size_t i = first; i < shown.size(); ++i) {
			const auto army = M::Army(shown[i].team);
			rml += "<div class=\"sv-ev sv-go\" id=\"sv-go" + std::to_string(i) + "\">" + B::Time(static_cast<float>(shown[i].t)) + "  "
				+ Esc(army ? army->name : std::string()) + (shown[i].kind == "commander" ? " lost a commander" : " was beaten") + "</div>";
		}
		if (shown.empty() && !far.later) rml += "<div class=\"sv-ev\">Nothing has happened yet</div>";
		if (far.later && marks.Until(far.Furthest()).size() == marks.All().size()) rml += "<div class=\"sv-ev\">No later events are known for this recording</div>";
		if (rml == cardDrawn) return;
		cardDrawn = rml;
		Text("sv-happened", rml);
		for (size_t i = first; i < shown.size(); ++i) OnClick("sv-go" + std::to_string(i), [this, t = shown[i].t] { jumpTo = t; });
	}

	void Refresh() {
		const bool replay = M::Replay();
		// a replay in Bulkhead has "Watch as" in the bar at the top; one who watches a running match keeps it in the score panel
		Class("sb-drive", "hidden", !(M::Spectating() || replay) || (replay && HudKit::El("rh-eyes") != nullptr));
		Class("tape", "hidden", !replay || hidden);   // Bulkhead's replay bar; the glass page has none
		if (!(M::Spectating() || replay) || hidden) {
			listOpen = false;
			DrawList();
			return;
		}
		const auto viewed = M::Army(M::MyTeam());
		Text("sv-army", M::FullView() ? std::string("Observer") : Esc(viewed ? viewed->name : std::string()));
		Class("sv-full", "on", M::FullView());
		Class("sv-prev", "hidden", true);
		Class("sv-next", "hidden", true);
		DrawList();
		if (replay) DrawWatch();
		const float speed = M::WantedSpeed();
		const bool paused = IsPaused();
		const int index = B::StepIndex(speed);
		// the slider may stand between two steps: the exact speed then
		std::string label = "x" + HudKit::Number(B::StepSpeed(index), "%.2g") + Fmt(" (%+d)", index - B::NORMAL);
		if (replay && std::abs(speed - B::StepSpeed(index)) > 0.01f) label = "x" + HudKit::Number(speed, "%.2f");   // DESIGN: the Lua's tolerance
		Text("sv-speed", label);
		const char* const act = Finished() ? "Restart" : (paused ? "Play" : "Pause");   // a finished replay offers a restart, not "Play"
		if (auto* button = HudKit::El("sv-pause"); button != nullptr && HudKit::El("tape") != nullptr) {   // Bulkhead's are signs
			Class("sv-pause", "again", Finished());
			HudKit::Attribute(*button, "tip", Finished() ? "Watch again from the start" : act);
		} else Text("sv-pause", act);
		Class("sv-pause", "on", paused);
		if (replay) {
			ScanMarks();
			B::HowFar().Note(demoEnded && length ? std::min(M::Seconds(), *length) : M::Seconds());
			if (length) B::WhoLeads().Note(M::Seconds(), *length);
			DrawMarks();
			float now = M::Seconds();
			if (demoEnded && length) now = std::min(now, *length);
			const float shown = drag && length ? *drag * *length : now;
			Text("sv-time", (drag ? "> " : "") + B::Time(shown) + " / " + B::Time(length));
			const float part = length && *length > 0.0f ? std::min(1.0f, shown / *length) : 0.0f;
			Style("sv-tl-fill", "width", std::min(1.0f, now / std::max(1.0f, length.value_or(1.0f))));
			Style("sv-tl-knob", "left", part);
			const int pos = slide.value_or(slider.Position(speed));
			Text("sv-sl-read", B::Readout(pos));
			Style("sv-sl-fill", "width", slider.Fraction(pos));
			Style("sv-sl-knob", "left", slider.Fraction(pos));
			Class("sv-tl", "drag", drag.has_value());
		}
		Class("sv-tlrow", "hidden", !replay);
		Class("sv-skip", "hidden", !replay);
	}
	static void Style(const char* id, const char* property, float part) {
		if (auto* e = HudKit::El(id)) HudKit::Style(*e, property, Percent(part));
	}

	static bool Over(const std::optional<HudKit::Rect>& r, float x, float y) {
		return r && x >= r->x && x <= r->x + r->width && y >= r->y - REACH && y <= r->y + r->height + REACH;
	}
	static float Fraction(const HudKit::Rect& r, float x) { return std::max(0.0f, std::min(1.0f, (x - r.x) / r.width)); }

	bool Press(float x, float y, int button) {
		if (button != 1 || !M::Replay() || hidden) return false;
		const auto timeline = HudKit::PanelRect("sv-tl");
		if (length && Over(timeline, x, y)) {
			if (const auto mark = marks.At(x, timeline->x, timeline->width, *length, HudKit::El("tape") != nullptr ? B::HowFar().Until() : B::Marks::EVER)) {
				LOG("[REPLAYBAR] mark %s army %d at %d s clicked", mark->kind.c_str(), mark->team, mark->t);
				Seek(static_cast<float>(mark->t));
				return true;
			}
			drag = Fraction(*timeline, x);
			Refresh();
			return true;
		}
		const auto bar = HudKit::PanelRect("sv-sl");
		if (!Over(bar, x, y)) return false;
		slide = slider.AtFraction((x - bar->x) / bar->width);
		Refresh();
		return true;
	}
	void Move(float x) {
		if (drag) {
			if (const auto r = HudKit::PanelRect("sv-tl")) drag = Fraction(*r, x);
			Refresh();
		}
		if (slide) {
			if (const auto r = HudKit::PanelRect("sv-sl")) {
				slide = slider.AtFraction((x - r->x) / r->width);
				Refresh();
			}
		}
	}
	void Release(float x) {
		if (drag) {
			if (const auto r = HudKit::PanelRect("sv-tl")) drag = Fraction(*r, x);
			const float part = *drag;
			drag.reset();
			if (length) Seek(part * *length);
		}
		if (slide) SetSliderSpeed(*slide);
		slide.reset();
	}

	B::Slider slider;
	B::Marks marks;
	std::optional<float> length;              // seconds
	B::FastForward fast;                      // the running jump: target, pause at the end, the user's speed
	std::optional<float> drag;                // the timeline knob held, 0..1
	std::optional<int> slide;                 // the speed slider held, its position; the speed is set on release (UI-374)
	std::optional<size_t> drawnMarks;
	std::optional<int> jumpTo;                // an event of the card clicked, seconds
	std::set<int> deadSeen;
	std::string markFile, listDrawn, watchDrawn, cardDrawn;
	bool listOpen = false;
	bool demoEnded = false;
	int lastFrame = -1;
	float stalled = 0.0f, since = REFRESH;
};

} // namespace

KT1_REGISTER_SYSTEM(HudSpecbar, 8012, HudSpecbar)

} // namespace KT1
