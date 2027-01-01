/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudTutorial, the guided first game: the prompt panel, the outlines on the panels a step names, the ring in the
// world, and the reports of what only the client sees ("tut:" messages). The director (LuaRules/Gadgets/tut_director.lua) owns the state.
// Words: tut.* of the game's texts; the steps: gamedata/tut_script. Off unless mod option tutorial=1 in a played game.
//
// Replaces:   code/LuaUI/Widgets/tut_ui.lua
// Switch:     mod option kt1_hudtutorial. Unsynced
// Reads:      game rules params tut_*, the camera, the selection, the HUD's panels
// Lua:        WG.tut { Step, StepDef, Active, Done, Ack, Skip, Leave, Report, Prompt, Ring }

#include "Game/KT1/Core/HudPanels/Tutorial.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>
#include <cstdlib>
#include <set>

namespace KT1 {
namespace {

namespace C = Core::HudPanels;
namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;
using Core::HudKit::Fmt;

constexpr char NAME[] = "HudTutorial";
constexpr const char* AVOID[] = {"eco", "session", "minimap", "orders", "build", "selstrip", "groups", "ucard", "clockbar", "alerts", "status",
	"bars", "info", "chat-chip", "pan-ping"};   // the last line: in the Bulkhead look alone
constexpr float MESSAGE = 6.0f;           // DESIGN: seconds a message shows
constexpr float PAN = 150.0f, ZOOM = 0.1f;   // PLACEHOLDER (plan section 5): elmos moved, share of the distance
constexpr float CLEARED = 0.5f;           // DESIGN: seconds; the cleared selection takes effect a frame later
constexpr float GROUP_EVERY = 0.25f;      // DESIGN: seconds between the questions for group 1
constexpr int ENOUGH = 2;                 // REQ tut_script: the practice army
constexpr S::Rgba GOLD{1.0f, 0.85f, 0.2f, 1.0f};   // DESIGN
constexpr int KEY_ENTER = 13, KEY_SKIP = 0x4000004E, KEY_LEAVE = 0x4000004D;   // DESIGN: Enter, Page Down, End

const Data::Node* Script(const char* part) {
	const auto* all = HudData::Table("gamedata/tut_script");
	return all == nullptr ? nullptr : all->Find(part);
}
float Param(const char* key, float def) { return M::Float(M::GameParam(key), def); }
std::string FieldOf(const Data::Node& n, const char* key) {
	const auto* f = n.Find(key);
	return f == nullptr ? std::string() : f->text;
}
std::vector<std::string> ListOf(const Data::Node* n, const char* key) {
	std::vector<std::string> out;
	if (const auto* f = n == nullptr ? nullptr : n->Find(key)) for (const auto& i: f->items) out.push_back(i.text);
	return out;
}
std::string Join(const std::vector<std::string>& list) {
	std::string out;
	for (const auto& s: list) out += (out.empty() ? "" : ",") + s;
	return out.empty() ? "none" : out;
}

class HudTutorial final: public HudKit::Panel {
public:
	HudTutorial(): Panel(PanelInfo(NAME, "LuaUI/Widgets/tut_ui.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {900, {   // DESIGN: the widget's layer
			{"step", "", "", {"hud.autoSelected.frame"}},
			{"lua", "tutorial"},
			{"api", "tut.Step", "step"}, {"api", "tut.StepDef", "stepdef"}, {"api", "tut.Active", "active"}, {"api", "tut.Done", "done"},
			{"api", "tut.Ack", "ack"}, {"api", "tut.Skip", "skip"}, {"api", "tut.Leave", "end"}, {"api", "tut.Report", "report"},
			{"api", "tut.Prompt", "prompt"}, {"api", "tut.Ring", "ring"},
			{"callin", "DrawScreen", "screen"}, {"callin", "DrawWorld", "world"},
			{"callin", "IsAbove", "above"}, {"callin", "MousePress", "press"}, {"callin", "KeyPress", "key", {"textFocus"}},
			{"shutdown", "", "shutdown"},
		}};
	}
	bool Ready() const override { return M::ModOption("tutorial") == "1" && !M::Spectating(); }
	void Taken() override { LOG("[TUT] interface ready"); }
	void Update(float dt) override {
		clock += dt;
		if (!ArgNil(0)) arrived = ArgNumber(0);
		Refresh();
		if (active && Current() != nullptr) Watch();
		CheckSpot();
	}
	int Event(const std::string& name) override {
		if (name == "screen") Screen();
		else if (name == "world") World();
		else if (name == "ack" || name == "skip" || name == "end") Choose(name);
		else if (name == "report") Report(ArgString(0));
		else if (name == "answer") Answer();
		else if (name == "shutdown") {
			if (!attended.empty()) Call("WG.hud.Attend");
		} else if (name == "load") Load();
		else return Reply(name);
		return 0;
	}

private:
	struct Cam { float x = 0, z = 0, d = 1; };

	const Data::Node* Current() const {
		const auto* steps = Script("steps");
		return steps == nullptr || step < 1 || step > static_cast<int>(steps->items.size()) ? nullptr : &steps->items[step - 1];
	}
	static float Value(const char* key, float def) {
		const auto* v = Script("values");
		const auto* f = v == nullptr ? nullptr : v->Find(key);
		return f == nullptr ? def : std::strtof(f->text.c_str(), nullptr);
	}
	std::string Text(const std::string& key) const { return HudData::T(key, {{"n", std::to_string(step)}, {"total", std::to_string(total)}}); }
	std::string Fill(const std::string& text) const {
		return C::FillKeys(text, [this](const std::string& id) {
			if (id == "tut_continue") return Text("tut.ui.continue_key");
			const auto key = HudActions::KeyName(id);
			return key.empty() ? Text("tut.ui.no_key") : C::KeyWords(key);
		});
	}
	std::string StepText(const Data::Node& st, const char* part) const { return Text("tut.s." + FieldOf(st, "id") + "." + part); }
	std::string Hint(const Data::Node& st) const {   // empty: the step has none
		const auto key = "tut.s." + FieldOf(st, "id") + ".hint", text = Text(key);
		return text == key || text == "[!" + key + "]" ? std::string() : text;
	}

	int Reply(const std::string& name) {
		enum { X, Y, BUTTON };                // DESIGN: argument places
		const auto* st = Current();
		if (name == "step") lua_pushnumber(L, static_cast<float>(step));
		else if (name == "active") lua_pushboolean(L, active && !done);
		else if (name == "done") lua_pushboolean(L, done);
		else if (name == "above") lua_pushboolean(L, !Hit(ArgNumber(X), ArgNumber(Y)).empty());
		else if (name == "press") lua_pushboolean(L, ArgNumber(BUTTON) == 1.0f && Press(Hit(ArgNumber(X), ArgNumber(Y))));
		else if (name == "key") lua_pushboolean(L, Key(ArgBool(0), static_cast<int>(ArgNumber(1))));
		else if (name == "ring") return PushRing();
		else if (name == "save") return Save();
		else if (st == nullptr) return 0;
		else if (name == "prompt") lua_pushstring(L, Fill(StepText(*st, "text")).c_str());
		else if (name == "stepdef") {
			lua_newtable(L);
			for (const char* f: {"id", "kind"}) {
				lua_pushstring(L, FieldOf(*st, f).c_str());
				lua_setfield(L, -2, f);
			}
		} else return 0;
		return 1;
	}
	int PushRing() const {
		const auto r = Ring();
		if (!r) return 0;
		for (const float v: {r->x, r->z, r->y}) lua_pushnumber(L, v);
		return 3;                             // DESIGN: results
	}
	static std::optional<U::Spot> Ring() {    // y: the radius
		const float x = Param("tut_wx", -1.0f);
		if (x < 0.0f) return std::nullopt;
		return U::Spot{x, Param("tut_wr", Value("ring_radius", 0.0f)), Param("tut_wz", 0.0f)};
	}

	// ---- after a load: the step's reported events, the camera base and the last message seen ----
	int Save() {
		const auto number = [this](const char* key, float v) {
			lua_pushnumber(L, v);
			lua_setfield(L, -2, key);
		};
		lua_newtable(L);
		number("step", static_cast<float>(step));
		number("msgRev", static_cast<float>(message));
		lua_newtable(L);
		for (const auto& e: sent) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, e.c_str());
		}
		if (clearedAt) number("cleared", *clearedAt);
		lua_setfield(L, -2, "sent");
		if (base) {
			lua_newtable(L);
			number("x", base->x);
			number("z", base->z);
			number("d", base->d);
			lua_setfield(L, -2, "base");
		}
		return 1;
	}
	void Load() {
		const int t = FIRST;
		if (!lua_istable(L, t)) return;
		const auto number = [this](int table, const char* key, float def) {
			lua_getfield(L, table, key);
			const float v = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : def;
			lua_pop(L, 1);
			return v;
		};
		step = static_cast<int>(number(t, "step", 0.0f));
		message = static_cast<int>(number(t, "msgRev", 0.0f));
		sent.clear();
		clearedAt.reset();
		base.reset();
		lua_getfield(L, t, "sent");
		if (const int at = lua_gettop(L); lua_istable(L, at))
			for (lua_pushnil(L); lua_next(L, at) != 0; lua_settop(L, at + 1)) {
				if (lua_type(L, at + 1) != LUA_TSTRING) continue;
				const std::string key = lua_tostring(L, at + 1);
				if (key == "cleared") clearedAt = 0.0f;   // a time on the interface clock, which restarts at 0
				else sent.insert(key);
			}
		lua_getfield(L, t, "base");
		if (const int at = lua_gettop(L); lua_istable(L, at)) base = Cam{number(at, "x", 0.0f), number(at, "z", 0.0f), number(at, "d", 1.0f)};
		lua_settop(L, t);
	}

	// ---- client reports ----
	void Report(const std::string& event) {
		if (sent.insert(event).second) RulesMsg("tut:ev:" + event);
	}
	static Cam CamNow() {
		const auto s = M::CameraState().state;
		const auto get = [&](std::initializer_list<const char*> keys, float def) {
			for (const char* k: keys) if (const auto f = s.find(k); f != s.end()) return f->second;
			return def;
		};
		return {get({"px"}, 0.0f), get({"pz"}, 0.0f), get({"dist", "height", "py"}, 1.0f)};
	}
	// The HUD flies the camera to the command unit and selects it once it arrives (UI-SPEC 3.3): not the player's own move or selection
	bool Settled() const {
		constexpr float AFTER = 45.0f, NEVER = 1800.0f;   // PLACEHOLDER: game frames after the arrival, or from the start without one
		const float frame = static_cast<float>(M::Frame());
		return arrived ? frame > *arrived + AFTER : frame > NEVER;
	}
	int ArmyIn(const std::vector<int>& units) const {
		const auto* v = Script("values");
		const auto* army = v == nullptr ? nullptr : U::Named(FieldOf(*v, "target_unit"));
		int n = 0;
		for (const int u: units) if (const auto* d = U::Of(L, u); d != nullptr && d == army) ++n;
		return n;
	}
	void Watch() {
		if (!Settled()) return;
		const auto list = ListOf(Current(), "events");
		const std::set<std::string> events(list.begin(), list.end());
		if (events.contains("pan") || events.contains("zoom")) {
			const auto c = CamNow();
			if (!base) base = c;
			const float dx = c.x - base->x, dz = c.z - base->z;
			if (dx * dx + dz * dz > PAN * PAN) Report("pan");
			if (std::fabs(c.d - base->d) > base->d * ZOOM) Report("zoom");
		}
		if (events.contains("select_command")) SelectLesson();
		if (!events.contains("select_army") && !events.contains("group_set")) return;
		if (ArmyIn(M::Selection()) >= ENOUGH) Report("select_army");
		if (!events.contains("group_set") || clock < groupAt) return;
		groupAt = clock + GROUP_EVERY;
		Call("WG.hudNative.Ask", {std::string(NAME), std::string("group"), std::string("panel"), std::string("HudSelect"), std::string("members"), 1.0f});
	}
	void SelectLesson() {                     // the game starts with the command unit selected: cleared, so the lesson is a click
		if (!clearedAt) {
			clearedAt = clock;
			M::ClearSelection();
		}
		if (clock - *clearedAt <= CLEARED) return;
		for (const int u: M::Selection()) if (const auto* d = U::Of(L, u); d != nullptr && d->Param("command_unit") == "1") Report("select_command");
	}
	void Answer() {                           // "group", the units of group 1
		const int at = FIRST + 1;
		if (!lua_istable(L, at)) return;
		std::vector<int> units;
		for (int i = 1; i <= static_cast<int>(lua_objlen(L, at)); ++i) {
			lua_rawgeti(L, at, i);
			units.push_back(static_cast<int>(lua_tonumber(L, -1)));
			lua_pop(L, 1);
		}
		if (ArmyIn(units) >= ENOUGH) Report("group_set");
	}

	// ---- state from the director ----
	void Refresh() {
		const int now = static_cast<int>(Param("tut_step", 0.0f));
		const bool wasOn = active && !done;
		active = Param("tut_active", 1.0f) == 1.0f;
		done = Param("tut_done", 0.0f) == 1.0f;
		if (now != step) {
			if (now > 0 && active && !done) Cue("tutorial_prompt");
			step = now;
			openedAt = clock;
			sent.clear();
			clearedAt.reset();
			base.reset();
		}
		const bool on = active && !done;
		const auto* st = on ? Current() : nullptr;
		const auto want = ListOf(st, "hud");
		if (want != attended || (wasOn && !on)) Attend(want, st);
		const auto* steps = Script("steps");
		total = static_cast<int>(Param("tut_total", steps == nullptr ? 0.0f : static_cast<float>(steps->items.size())));
		const int rev = static_cast<int>(Param("tut_msg_rev", 0.0f));
		if (rev == message) return;
		message = rev;
		constexpr const char* KEYS[] = {"tut.ui.restart", "tut.ui.restored", "tut.ui.skipped"};
		const int code = static_cast<int>(Param("tut_msg", 0.0f));
		note = code >= 1 && code <= static_cast<int>(std::size(KEYS)) ? Text(KEYS[code - 1]) : std::string();
		noteUntil = clock + MESSAGE;
	}
	void Attend(const std::vector<std::string>& want, const Data::Node* st) {
		attended = want;
		Call("WG.hud.Attend", std::vector<HudKit::Value>(want.begin(), want.end()));
		if (st == nullptr || HudKit::Document() == nullptr) return;
		for (const auto& id: want)            // a HUD restyle that drops an id shows up in the run's log
			if (HudKit::El(id) == nullptr) LOG("[TUT] hud element missing: %s (step %s)", id.c_str(), FieldOf(*st, "id").c_str());
	}
	void Cue(const char* name) { Call("WG.sound.UI", {std::string(name)}); }   // docs/audio/MANIFEST.md
	void Choose(const std::string& what) {
		Cue(what == "ack" ? "tutorial_continue" : "tutorial_skip");
		RulesMsg("tut:" + what);
	}

	// ---- the panel's place ----
	std::optional<C::Area> Area(const std::string& id) const {
		constexpr float LEAST = 4.0f;         // DESIGN: pixels
		// the Bulkhead look folds the session buttons away: the button that opens them stands for them
		const auto r = hidden ? std::nullopt : HudKit::PanelRect(id == "session" && Bulkhead() ? "sc-menu" : id);
		if (!r || r->width < LEAST || r->height < LEAST) return std::nullopt;
		return C::Area{r->x, r->y, r->width, r->height};
	}
	std::vector<std::string> Hits(const C::Area& a) const {
		std::vector<std::string> out;
		for (const char* id: AVOID) if (const auto b = Area(id); b && C::Overlap(a, *b) && (Bulkhead() || std::string_view(id) != "info")) out.push_back(id);
		return out;
	}
	C::Area Spot(float w, float h, float k) const {   // the first of some places that hides no shown panel
		constexpr float EDGE = 24.0f, ROW = 120.0f, HIGH = 0.62f, HALF = 0.5f;   // DESIGN
		const auto v = HudKit::ViewSize();
		const float m = EDGE * k, top = v.height - m;
		const auto below = [&](const char* id) {
			const auto a = Area(id);
			return a ? std::min(top, a->y - m) : top - ROW * k;
		};
		const C::Area at[] = {{m, below("eco") - h, w, h}, {v.width - w - m, below("session") - h, w, h}, {(v.width - w) * HALF, below("clockbar") - h, w, h},
			{m, v.height * HIGH - h * HALF, w, h}};
		for (const auto& a: at) if (a.y >= m && Hits(a).empty()) return a;
		return {at[0].x, std::max(m, at[0].y), w, h};
	}
	float PanelScale() const { return HudKit::ViewSize().height / 1080.0f * Scale(); }   // DESIGN: the design height
	float Pulse(float low, float swing, float speed) const { return ProfileIs("reducemotion", true) ? 1.0f : low + swing * std::sin(clock * speed); }

	// ---- drawing ----
	void Outline(const std::string& id) const {
		constexpr float OUT = 3.0f, LOW = 0.55f, SWING = 0.45f, SPEED = 5.0f;   // DESIGN
		const auto a = Area(id);
		if (!a) return;
		auto c = GOLD;
		c.a = Pulse(LOW, SWING, SPEED);
		const float x0 = a->x - OUT, y0 = a->y - OUT, x1 = a->x + a->w + OUT, y1 = a->y + a->h + OUT;
		S::Loop(c, OUT, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
		S::End();
	}
	void Button(const std::string& label, const C::Area& a, const char* id, bool primary = false) {
		constexpr float HALF = 0.5f, BASE = 0.3f;   // DESIGN
		buttons.emplace_back(id, a);
		HudDraw::Rect(primary ? S::Rgba{0.2f, 0.45f, 0.8f, 0.95f} : S::Rgba{0.12f, 0.14f, 0.18f, 0.95f}, {a.x, a.y, a.x + a.w, a.y + a.h});   // DESIGN
		HudDraw::Text(label, a.x + a.w * HALF, a.y + a.h * BASE, a.h * HALF, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Centre);
	}
	void Screen() {
		buttons.clear();
		++calls;
		const auto* st = Current();
		if (!active || st == nullptr) {
			++early;
			return;
		}
		for (const auto& id: ListOf(st, "hud")) Outline(id);
		constexpr float WIDTH = 440.0f, PAD = 14.0f, SIZE = 20.0f, SMALL = 17.0f, ROW = 1.3f, BUTTONS = 44.0f, HEAD = 2.7f, FOOT = 1.2f;   // DESIGN
		constexpr float HINT_GAP = 0.5f, NOTE_GAP = 1.5f, HALF_MINUTE = 60.0f;   // DESIGN
		const float k = PanelScale(), w = WIDTH * k, pad = PAD * k, size = SIZE * k, small = SMALL * k;
		const auto wrap = [&](const std::string& text) { return C::WrapWords(text, w - pad - pad, [&](const std::string& s) { return HudDraw::TextWidth(s) * small; }); };
		const auto lines = wrap(Fill(StepText(*st, "text")));
		std::vector<std::string> hint;
		if (clock - openedAt > Value("hint_after_s", HALF_MINUTE))
			if (const auto text = Hint(*st); !text.empty()) hint = wrap(Text("tut.ui.hint_label") + ": " + Fill(text));
		const bool noted = !note.empty() && clock < noteUntil;
		const float rows = static_cast<float>(lines.size()) + (hint.empty() ? 0.0f : static_cast<float>(hint.size()) + HINT_GAP) + (noted ? NOTE_GAP : 0.0f);
		const auto a = Spot(w, pad + pad + size * HEAD + small * ROW * rows + BUTTONS * k + small * FOOT, k);
		if (drawnStep != step) drawnTimes = 0;
		drawnStep = step;
		++drawnTimes;
		drawnAt = a;
		HudDraw::Rect({0.05f, 0.07f, 0.1f, 0.88f}, {a.x, a.y, a.x + w, a.y + a.h});               // DESIGN
		HudDraw::Rect({0.2f, 0.45f, 0.8f, 1.0f}, {a.x, a.y + a.h - 4.0f * k, a.x + w, a.y + a.h});   // DESIGN
		float y = a.y + a.h - pad - size;
		const auto text = [&](const std::string& s, float lift, float px, const S::Rgba& c) { HudDraw::Text(s, a.x + pad, y + lift, px, c); };
		text(Fill(Text("tut.ui.step")) + "   " + Text("tut.ui.header"), size * 0.2f, small * 0.9f, {0.6f, 0.7f, 0.85f, 1.0f});   // DESIGN
		y -= size * FOOT;
		text(StepText(*st, "title"), 0.0f, size, {1.0f, 0.9f, 0.5f, 1.0f});                       // DESIGN
		y -= size * 0.5f;                                                                         // DESIGN
		const auto rowsOf = [&](const std::vector<std::string>& list, const S::Rgba& c) {
			for (const auto& s: list) {
				y -= small * ROW;
				text(s, 0.0f, small, c);
			}
		};
		rowsOf(lines, {0.92f, 0.94f, 0.97f, 1.0f});                                               // DESIGN
		if (!hint.empty()) y -= small * HINT_GAP;
		rowsOf(hint, {0.6f, 0.9f, 0.6f, 1.0f});                                                   // DESIGN
		if (noted) {
			y -= small * NOTE_GAP;
			text(note, 0.0f, small, {1.0f, 0.7f, 0.4f, 1.0f});                                    // DESIGN
		}
		Row(*st, a, k, pad, small);
		HudDraw::End();
	}
	void Row(const Data::Node& st, const C::Area& a, float k, float pad, float small) {
		constexpr float HEIGHT = 2.0f * 15.0f, CONTINUE = 120.0f, SKIP = 110.0f, ALL = 130.0f, GAP = 10.0f, UP = 1.2f;   // DESIGN
		const float y = a.y + pad + small * UP;
		float x = a.x + pad;
		if (FieldOf(st, "kind") == "ack") {
			Button(Text("tut.ui.continue"), {x, y, CONTINUE * k, HEIGHT * k}, "ack", true);
			x += (CONTINUE + GAP) * k;
		}
		Button(Text("tut.ui.skip_step"), {x, y, SKIP * k, HEIGHT * k}, "skip");
		Button(Text("tut.ui.skip_all"), {x + (SKIP + GAP) * k, y, ALL * k, HEIGHT * k}, "end");
		HudDraw::Text(Text("tut.ui.skip_keys"), a.x + pad, a.y + pad * 0.6f, small * 0.8f, {0.55f, 0.6f, 0.68f, 1.0f});   // DESIGN
	}
	void World() const {
		if (!active || done) return;
		const auto r = Ring();
		if (!r) return;
		constexpr float WIDTH = 4.0f, INNER = 0.6f, LOW = 0.6f, SWING = 0.4f, SPEED = 4.0f;       // DESIGN
		constexpr int PARTS = 48;                                                                  // DESIGN
		const U::Spot at{r->x, U::Height(r->x, r->z), r->z};
		auto c = GOLD;
		c.a = Pulse(LOW, SWING, SPEED);
		S::DepthTest(true);
		S::GroundCircle(c, WIDTH, at, r->y, PARTS);
		c.a *= INNER;
		S::GroundCircle(c, WIDTH, at, r->y * INNER, PARTS);
		S::End();
		S::DepthTest(false);
	}

	// Scripted runs (tut_bot): once a step, on the second frame that drew the panel, its spot against the shown HUD panels in the log, with
	// tut_shots=1 a screenshot too. A step that ends before a frame drew its panel is logged as not drawn.
	void CheckSpot() {
		const auto bot = M::ModOption("tut_bot");
		if (bot.empty() || bot == "0") return;
		const bool shots = M::ModOption("tut_shots") == "1";
		const auto* steps = Script("steps");
		if (seen != step) {
			if (shots && seen > 0 && logged != seen && steps != nullptr && seen <= static_cast<int>(steps->items.size()))   // headless runs never draw
				LOG("[TUT] panel step %d %s: not drawn (the step ended before a frame drew it; DrawScreen calls %d, early returns %d, active %s)", seen,
					FieldOf(steps->items[seen - 1], "id").c_str(), calls, early, active ? "true" : "false");
			seen = step;
			calls = early = 0;
		}
		const auto* st = Current();
		if (logged == step || !active || st == nullptr || drawnStep != step || drawnTimes < 2) return;   // DESIGN: the second frame
		logged = step;
		std::vector<std::string> shown;
		for (const char* id: AVOID) if (Area(id)) shown.push_back(id);
		const auto v = HudKit::ViewSize();
		LOG("[TUT] panel step %d %s at %.0f,%.0f size %.0fx%.0f of %.0fx%.0f; overlaps: %s; HUD shown: %s; attended: %s", step, FieldOf(*st, "id").c_str(),
			drawnAt.x, drawnAt.y, drawnAt.w, drawnAt.h, v.width, v.height, Join(Hits(drawnAt)).c_str(), Join(shown).c_str(), Join(attended).c_str());
		if (shots) Command("screenshot png");
	}

	// ---- input ----
	std::string Hit(float x, float y) const {
		for (const auto& [id, b]: buttons) if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h) return id;
		return {};
	}
	bool Press(const std::string& id) {
		if (!id.empty()) Choose(id);
		return !id.empty();
	}
	bool Key(bool typing, int key) {          // Enter: continue, Page Down: skip the step, End: leave
		const auto* st = Current();
		if (!active || st == nullptr) return false;
		if (key == KEY_ENTER && FieldOf(*st, "kind") == "ack" && !typing) return Press("ack");
		return key == KEY_SKIP ? Press("skip") : key == KEY_LEAVE && Press("end");
	}

	int step = 0, total = 0, message = 0;
	bool active = true, done = false;
	float clock = 0.0f, openedAt = 0.0f, noteUntil = 0.0f, groupAt = 0.0f;
	std::set<std::string> sent;               // events already reported in the step
	std::optional<float> clearedAt, arrived;
	std::optional<Cam> base;                  // the step's camera
	std::string note;
	std::vector<std::string> attended;
	std::vector<std::pair<std::string, C::Area>> buttons;   // drawn last frame
	int logged = 0, seen = 0, drawnStep = 0, drawnTimes = 0, calls = 0, early = 0;
	C::Area drawnAt;
};

} // namespace

KT1_REGISTER_SYSTEM(HudTutorial, 8099, HudTutorial)

} // namespace KT1
