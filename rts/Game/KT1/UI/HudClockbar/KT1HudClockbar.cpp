/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: the top bar's time group: clock, speed and its control, pause (code/LuaUI/Widgets/hud_score.lua). Step argument: nil, or
// true / false to stand in for the pointer over the bar.

#include "Game/KT1/Core/HudClockbar/Speed.h"
#include "Game/KT1/Core/HudSession/Menu.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudClockbarReads.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudStores.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <ctime>

namespace KT1 {
namespace {

namespace C = Core::HudClockbar;
namespace M = HudMatch;
using HudKit::Class;

constexpr char NAME[] = "HudClockbar";
constexpr char OWNER[] = "data-kt1-hud-clockbar";
constexpr float REFRESH = 1.0f, CENTRE = 0.25f;   // DESIGN: seconds, as the Lua
constexpr float OVER_PAD = 12.0f;         // DESIGN: pixels of margin around the bar and up to the screen top
constexpr float BOX = 300.0f;             // DESIGN: dp, the hover box's width in the sheet
constexpr int HOVER_DEPTH = 8;            // DESIGN: levels of the hovered element's parents
constexpr std::array BOXES{"sc-menu", "cb-pause", "cb-slower", "cb-faster"};

class HudClockbar final: public HudKit::Panel {
public:
	HudClockbar(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_score.lua (top clockbar)")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-35, {   // DESIGN: the widget's layer
			{"api", "hudScore.ClockBar", "draw"},
			{"api", "hudScore.StepSpeed", "step"},
			{"api", "hudScore.OverBar", "over"},
			{"api", "hudScore.SpeedAllowed", "allowed"},
			// REQ audit-hotkeys 2026-12-19: the numpad keys of the original (slow down, speed up, normal speed)
			{"action", "slowdown", "slower"},
			{"action", "speedup", "faster"},
			{"action", "resetspeed", "normal"},
			{"callin", "GamePaused", "draw"},
			{"on", "keys", "keys"},
		}};
	}
	void Attach() override {
		OnClick("cb-slower", [this] { StepSpeed(-1); Draw(); });
		OnClick("cb-faster", [this] { StepSpeed(1); Draw(); });
		OnClick("cb-speed", [this] { ResetSpeed(); Draw(); });   // the readout puts the speed back to normal
		OnClick("cb-pause", [this] { Call("WG.actions.Run", {std::string("pausegame")}); });
	}
	void Taken() override {
		shift.clear();
		const auto take = [this](const char* id) {   // the shift the Lua gave the part
			auto* e = HudKit::El(id);
			const auto* top = e == nullptr ? nullptr : e->GetLocalProperty("top");
			if (top == nullptr) return;
			if (const auto v = C::FontPixels(top->ToString(), 1.0f)) shift[id] = *v;
		};
		for (const char* id: BOXES) take(id);
		over.reset();
		Draw();
		Keys();
		if (auto* bar = HudKit::El("clockbar")) bar->SetAttribute(OWNER, true);
	}
	void Released() override {
		if (auto* bar = HudKit::El("clockbar")) bar->RemoveAttribute(OWNER);
		if (auto* clock = HudKit::El("cb-clock")) {
			clock->RemoveAttribute("tip");
			clock->RemoveAttribute("tipdesc");
		}
	}

	void Update(float dt) override {
		since += dt;
		Retry(dt);
		const bool now = ArgNil(0) ? Over() : ArgBool(0);
		if (now != over) {
			over = now;
			Class("clockbar", "idle", !now);
		}
		const float speed = M::WantedSpeed();
		// Track the simulation second, including fast-forward and replay seeks.
		if (static_cast<int>(M::Seconds()) != lastSecond || since >= REFRESH || speed != shown) Draw();
		centred += dt;
		if (centred < CENTRE) return;
		centred = 0.0f;
		Centre();
	}

	int Event(const std::string& name) override {
		if (name == "draw") Draw();
		else if (name == "keys") Keys();
		else if (name == "step") StepSpeed(static_cast<int>(ArgNumber(0)));
		else if (name == "slower" || name == "faster") { StepSpeed(name == "faster" ? 1 : -1); Draw(); }
		else if (name == "normal") { ResetSpeed(); Draw(); }
		else if (name == "allowed") {
			lua_pushboolean(L, MayChange());
			return 1;
		} else if (name == "over") {
			lua_pushboolean(L, Over());
			return 1;
		}
		return 0;
	}

private:
	void Keys() {                                 // the tooltip names the speed keys of the map in force
		const auto keys = [](const char* action) {
			std::string out;
			for (const auto& k: HudActions::Map().Keys(action)) out += (out.empty() ? "" : ", ") + k;
			return out.empty() ? std::string("none") : out;
		};
		const std::string tip = "Slower: " + keys("slowdown") + ". Faster: " + keys("speedup") + ". Normal: " + keys("resetspeed") + " or click the speed.";
		for (const char* id: {"cb-slower", "cb-speed", "cb-faster"})
			if (auto* e = HudKit::El(id)) e->SetAttribute("tipdesc", tip);
	}
	static bool HostOnly() { return M::IsOne(M::GameParam("mch_speed_host_only")); }
	static bool IsHost() {
		const auto me = M::Player(M::MyPlayer());
		return me && me->name == M::ModOption("host_name");
	}
	static bool MayChange() {
		C::Match m;
		for (const auto& p: M::Players()) m.humans += p.active && !p.spectator;
		m.cheats = M::Cheating();
		m.adjustable = M::String(M::GameParam("mch_game_speed")) == "adjustable";
		m.hostOnly = HostOnly();
		m.isHost = IsHost();
		return C::MayChange(m);
	}

	void StepSpeed(int dir) {
		const auto target = C::NextStep(M::WantedSpeed(), dir);
		if (target) SetSpeed(*target);
	}
	void ResetSpeed() {
		const float now = M::WantedSpeed();
		if (now != 1.0f) SetSpeed(1.0f);
	}
	void SendSpeed(float target) {
		const bool adjustable = M::IsOne(M::GameParam("mch_set_game_speed")) && M::String(M::GameParam("mch_game_speed")) == "adjustable";
		for (const auto& command: C::Commands(HudKit::Number(target, "%.14g"), HostOnly(), IsHost(), adjustable)) Command(command);
	}
	void SetSpeed(float target) {
		if (!MayChange()) {
			LOG("[HUD] game speed change refused: not allowed in this match");
			return;
		}
		const float now = M::WantedSpeed();
		pending.Start(target, now);
		SendSpeed(target);
	}
	void Retry(float dt) {
		const float now = M::WantedSpeed();
		const auto act = pending.Tick(dt, now);
		if (act == C::Pending::Act::Retry && MayChange()) SendSpeed(pending.target);
		else if (act == C::Pending::Act::GiveUp) LOG("[HUD] game speed did not change after a click (asked %.2f)", pending.target);
	}

	bool Over() const {
		auto* bar = HudKit::El("clockbar");
		if (bar == nullptr || hidden) return false;
		auto* e = HudKit::Hover();
		for (int i = 0; i < HOVER_DEPTH && e != nullptr; ++i, e = e->GetParentNode()) if (e->GetId() == "clockbar") return true;
		const auto at = HudUnits::Mouse();
		const float l = bar->GetAbsoluteLeft(), t = bar->GetAbsoluteTop(), w = bar->GetOffsetWidth(), h = bar->GetOffsetHeight();
		return w > 0.0f && at.x >= l - OVER_PAD && at.x < l + w + OVER_PAD && at.y >= 0.0f && at.y < t + h + OVER_PAD;
	}

	void Draw() {
		since = 0.0f;
		shown = M::WantedSpeed();
		const auto input = ReadHudClockbar(L, MayChange());
		if (!input) return;
		lastSecond = static_cast<int>(input->seconds);
		const auto out = C::Project(*input);
		HudKit::Text("cb-clock", Core::HudKit::Fmt("%02d:%02d", out.minutes, out.seconds));
		if (auto* clock = HudKit::El("cb-clock")) {
			HudKit::Attribute(*clock, "tip", "Game time " + C::FullTime(input->frozenSeconds.value_or(input->seconds)));
			const auto now = std::time(nullptr);
			if (const auto* local = std::localtime(&now)) {
				const int seconds = local->tm_hour * 3600 + local->tm_min * 60 + local->tm_sec;
				HudKit::Attribute(*clock, "tipdesc", "Local time " + C::FullTime(seconds));
			}
		}
		// audit-game-speed-pause: as the original, requested and actual rate, signed: "+2 / +2"
		HudKit::Text("cb-speed", Core::HudKit::Fmt("%+d / %+d", C::RateOf(input->requested), C::RateOf(input->actual)));
		if (auto* speed = HudKit::El("cb-speed"))
			HudKit::Attribute(*speed, "tip", "Game speed " + HudKit::Number(input->actual, "%.1f") + "x / requested " + HudKit::Number(input->requested, "%.1f") + "x");
		Class("cb-speed", "lag", out.lag);
		Class("clockbar", "fixed", out.fixed);
		Class("cb-slower", "off", out.fixed);
		Class("cb-faster", "off", out.fixed);
		Class("clockbar", "paused", out.paused);
		Class("cb-pause", "on", out.paused);
		if (Bulkhead()) DrawBox(out);
	}

	// Bulkhead: the multiplier under the time at any speed but 1.0, and the box that opens on it
	void DrawBox(const C::Readout& out) {
		const std::string times = C::Times(out.speed);
		const bool off = times != C::Times(1.0f);
		Class("clk-time", "off", off);
		Class("clk-mult", "lag", out.lag);
		HudKit::Text("clk-mult", off ? times : "");
		HudKit::Text("cb-speed", out.paused ? HudData::T("hud.clock.paused") : times);
		const auto part = [this](const char* key) {
			const auto v = M::TeamParam(L, M::MyTeam(), key);
			const auto* n = std::get_if<float>(&v);
			return n == nullptr || *n < 0.0f ? std::string() : Core::HudKit::Thousands(static_cast<int>(*n));
		};
		const std::string count = part("mch_count"), cap = part("mch_cap");
		const bool all = M::Spectating() && M::FullView();
		HudKit::Text("clk-units", all || count.empty() || cap.empty() ? "" : HudData::T("hud.clock.units", {{"n", count}, {"cap", cap}}));
		std::string news;
		for (const auto& line: hudNews) news += "<p>" + Core::HudKit::Esc(line) + "</p>";
		HudKit::Text("clk-news", news);
		auto* time = HudKit::El("clk-time");
		auto* box = HudKit::El("clk-more");
		if (time == nullptr || box == nullptr) return;
		const float left = time->GetAbsoluteLeft(), dp = HudKit::DpRatio();   // the box stays on the screen
		HudKit::Style(*box, "left", HudKit::Number(Core::HudSession::Centred(left + time->GetOffsetWidth() / 2.0f, BOX * dp, HudKit::ViewSize().width) - left, "%.0f") + "px");   // DESIGN: half
	}

	// Only reposition the buttons. The fixed-height readouts use line-height for centering.
	// A replaced text node can report an unset baseline until the next layout pass.
	void Centre() {
		if (Bulkhead()) return;           // the sheet centres them, and the speed has a line of its own
		auto* bar = HudKit::El("clockbar");
		if (bar == nullptr || bar->GetOffsetHeight() <= 0.0f) return;
		const float middle = bar->GetAbsoluteTop() + bar->GetOffsetHeight() / 2.0f;   // DESIGN: the middle
		const auto place = [&](const char* id) {
			auto* e = HudKit::El(id);
			if (e == nullptr || e->GetOffsetHeight() <= 0.0f) return;
			const float seen = e->GetAbsoluteTop() + e->GetOffsetHeight() / 2.0f;
			const auto found = shift.find(id);
			const auto next = C::Shift(found == shift.end() ? std::nullopt : std::optional<float>(found->second), middle, seen);
			if (!next) return;
			shift[id] = *next;
			HudKit::Style(*e, "position", "relative");
			HudKit::Style(*e, "top", HudKit::Number(*next, "%.1f") + "px");
		};
		for (const char* id: BOXES) place(id);
	}

	C::Pending pending;
	std::map<std::string, float> shift;   // pixels
	std::optional<bool> over;
	int lastSecond = -1;
	float shown = -1.0f, since = REFRESH, centred = CENTRE;
};

} // namespace

KT1_REGISTER_SYSTEM(HudClockbar, 8003, HudClockbar)

} // namespace KT1
