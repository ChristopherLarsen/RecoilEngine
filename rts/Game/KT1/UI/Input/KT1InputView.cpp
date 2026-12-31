/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Camera bookmarks, wide view and camera back, the armed order's Shift rule (UI-139 v2) and the range rings (UI-SPEC 6.9.1,
// UI-GAP-017) of code/LuaUI/Widgets/hud_camera.lua. The rings' colours and styles are Core/Input/Rings.h's.

#include "Game/KT1/UI/MinimapRings.h"
#include "System/Log/ILog.h"
#include "InputPanel.h"

#include "Game/KT1/Core/Input/CameraPositions.h"
#include "Game/KT1/Core/Input/KeptOutline.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Prof/KT1ScopeTimer.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Rendering/GL/myGL.h"
#include "System/Config/ConfigHandler.h"

#include <map>
#include <sstream>

CONFIG(int, KT1RingOutlineRate).defaultValue(0).minimumValue(0).maximumValue(60).description("How often a second the merged outline of the range rings is worked out while units move; its arcs follow their units in every picture. 0: in every picture.");

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputView";
constexpr float GLIDE = 0.3f;             // DESIGN: seconds, camera back
constexpr int SLOTS = 10;                 // parity plan 2 C-9: bookmarks
constexpr size_t BACK = 10;    // DESIGN: kept states
constexpr int SEGMENTS = 128;              // DESIGN: of a ring
constexpr float LIFT = 3.0f;              // DESIGN: elmos
constexpr float SHADOW_SHARE = 0.55f, SHADOW_WIDTH = 2.0f;                      // DESIGN (2026-10-30)
constexpr float WEAPON = 0.82f, WEAPON_WIDTH = 2.0f;                             // DESIGN: close-view opacity, pixels
constexpr float INTEL_BRIGHT = 0.86f, INTEL_FAINT = 0.4f;                        // DESIGN (2026-10-31)
constexpr float INTEL_WIDTH = 2.0f, INTEL_WIDTH_FAINT = 1.0f;                   // DESIGN: pixels
constexpr float MERGED_WIDTH = 1.6f * 1.5f;                                     // DESIGN (UI-GAP-017 R3)
constexpr float LABEL_OFF = 16.0f, LABEL = 14.0f;                               // DESIGN: pixels
// first-minute 12: build reach reads at the opening zoom and wider: its own thicker stroke, a full dark edge and a larger label
constexpr float BUILD_WIDTH = 3.0f, BUILD_SHADOW = 4.0f, BUILD_LABEL = 17.0f;    // DESIGN: pixels

const std::pair<const char*, const char*> WORDS[] = {{"direct", "direct fire"}, {"indirect", "indirect fire"}, {"antiair", "anti-air"}, {"antinaval", "anti-naval"},
	{"defence", "defensive structures"}, {"build", "build reach"}, {"mil", "military range"}, {"radar", "radar"}, {"sonar", "sonar"}, {"omni", "omni"}, {"stealth_radar", "radar stealth"},
	{"stealth_sonar", "sonar stealth"}, {"cloak_field", "cloak field"}, {"jam", "jamming"}};
std::string LabelOf(const I::RangeRing& g) {
	for (const auto& [role, word]: WORDS) if (g.role == role) return g.name + ": " + word;
	return g.name + ": " + g.role;
}

class InputView final: public InputPanel {
public:
	InputView(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_view.lua (hud_camera)")) { self = this; Input::OnGiven(&InputView::NativeGiven); }
	~InputView() { if (self == this) { self = nullptr; Input::OnGiven(nullptr); } }

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		HudKit::Entry out{-44, {           // DESIGN: the widget's layer
			{"lua", "view", ""},
			{"step", "", ""},
			{"action", "wideview", "wide"},
			{"action", "camback", "back"},
			{"action", "cam_recall_prev", "previous"},
			{"action", "cam_listadd", "listadd"},
			{"action", "cam_listnext", "listnext"},
			{"action", "cam_listremove", "listremove"},
			{"action", "ranges", "ranges", {"inputView.Filters"}},
			{"callin", "CommandNotify", "given", {"~3"}},
			{"callin", "UnitCommand", "ordered", {"~6"}},
			{"callin", "KeyPress", "keydown"},
			{"callin", "KeyRelease", "keyup"},
			{"callin", "DrawWorld", "draw", {"inputView.Filters"}},
			{"callin", "DrawScreen", "label"},
			{"api", "hudCamera.Save", "save"},
			{"api", "hudCamera.Recall", "recall"},
			{"api", "hudCamera.Back", "back"},
			{"api", "hudCamera.Remember", "remember"},
			{"api", "hudCamera.Wide", "wide"},
			{"api", "hudCamera.IsWide", "iswide"},
			{"api", "hudCamera.Ranges", "shown"},
			{"api", "hudCamera.SetRanges", "setranges"},
			{"api", "hudCamera.Drawn", "drawn"},
			{"api", "hudCamera.LabelAt", "labelat"},
			{"api", "hudCamera.Bookmark", "bookmark"},
			{"api", "hudCamera.ListAdd", "listadd"},
			{"api", "hudCamera.ListNext", "listnext"},
			{"api", "hudCamera.ShiftReleased", "shiftup"},
			{"api", "hudCamera.QueuedInHold", "queued"},
		}};
		static const char* const places[SLOTS][3] = {{"cam_recall_1", "cam_save_1", "=1"}, {"cam_recall_2", "cam_save_2", "=2"},   // DESIGN: the actions' names
			{"cam_recall_3", "cam_save_3", "=3"}, {"cam_recall_4", "cam_save_4", "=4"}, {"cam_recall_5", "cam_save_5", "=5"},
			{"cam_recall_6", "cam_save_6", "=6"}, {"cam_recall_7", "cam_save_7", "=7"}, {"cam_recall_8", "cam_save_8", "=8"},
			{"cam_recall_9", "cam_save_9", "=9"}, {"cam_recall_10", "cam_save_10", "=10"}};
		for (const auto& [recall, save, n]: places) {
			out.doors.push_back({"action", recall, "recall", {n}});
			out.doors.push_back({"action", save, "save", {n}});
		}
		return out;
	}
	void Taken() override {
		intelOf.clear();
		Looks();
	}
	void Update(float) override {
		// UI-139: the Shift hold as the key state shows it each frame; the key events did not reach this panel ([UI139E] L16080)
		ObserveHold(U::Keys().shift);
		PortLeavesTest();
	}
	int Event(const std::string& name) override {
		if (name == "given" || name == "ordered") return Given(name == "ordered");
		if (name == "iswide") return Answer(!wide.empty());
		if (name == "shown") return Answer(ranges);
		if (name == "queued") return Answer(hold.queued);
		if (name == "bookmark") {
			const auto found = slots.find(Slot());
			if (found == slots.end()) return 0;
			lua_createtable(L, 0, static_cast<int>(found->second.size()));
			for (const auto& [key, value]: found->second) {
				lua_pushnumber(L, value);
				lua_setfield(L, -2, key.c_str());
			}
			return 1;
		}
		if (name == "saved") return PushText(Saved());
		if (name == "drawn") {
			lua_pushnumber(L, weapons);
			lua_pushnumber(L, intel);
			return 2;                      // DESIGN: results
		}
		if (name == "labelat") {
			if (hidden) return 0;
			const auto* g = I::RingAt(drawn, labelEdges, ArgNumber(0), ArgNumber(1));
			return g == nullptr ? 0 : PushText(LabelOf(*g));
		}
		if (name == "restore") Restore(ArgString(0));
		else if (name == "wide") Wide();
		else if (name == "back") Back();
		else if (name == "previous") Previous();
		else if (name == "remember") Remember();
		else if (name == "save") slots[Slot()] = Now();
		else if (name == "recall") {
			if (const auto found = slots.find(Slot()); found != slots.end()) {
				previous = Now();
				Jump(found->second);
			}
		} else if (name == "listadd") list.Add(Now());
		else if (name == "listnext") {
			if (const auto* view = list.Next()) Jump(*view);
		} else if (name == "listremove") list.Remove();
		else if (name == "ranges") {     // UI-SPEC 6.9.1: not with every filter off
			if (ranges || I::Filters{ArgString(0)}.Any()) ranges = !ranges;
		} else if (name == "setranges") ranges = ArgBool(0);
		else if (name == "shiftup") ObserveHold(false);
		else if (name == "keydown" || name == "keyup") {
			// Lua receives SDL 1.2 key codes. Use the live modifier state so
			// releasing one Shift while the other remains down keeps the hold.
			ObserveHold(U::Keys().shift);
			return Answer(false);
		} else if (name == "draw") Draw(ArgString(0));
		else if (name == "label") Label();
		return 0;
	}

private:
	using State = Input::State;

	int PushText(const std::string& text) const {
		lua_pushlstring(L, text.data(), text.size());
		return 1;
	}
	// test only (mod option kt1_portleavestest 19-025 / 19-026): the list's remove takes one entry; all slots and
	// restore-previous have actions with keys, a saved slot 10 is kept and the previous view is used up by its restore
	void PortLeavesTest() {
		if (testDone || gs->frameNum <= 0) return;
		testDone = true;
		if (PortLeaves::Wanted("19-025")) {
			const auto saved = Saved();
			list = {};
			for (const float x: {1.0f, 2.0f, 3.0f}) list.Add({{"px", x}});
			const auto* view = list.Next();
			const bool second = view && view->at("px") == 2.0f;
			list.Remove();
			Restore(Saved());
			view = list.Next();
			const bool ok = second && list.saved.size() == 2 && view && view->at("px") == 3.0f;
			Restore(saved);
			LOG("[PL19] 19-025 position list remove %s", ok ? "ok" : "FAIL");
		}
		if (PortLeaves::Wanted("19-026")) {
			const auto saved = Saved();
			bool ok = !HudActions::KeyName("cam_recall_prev").empty();
			for (int n = 1; n <= SLOTS; ++n) {
				const auto id = std::to_string(n);
				ok = ok && !HudActions::KeyName("cam_recall_" + id).empty() && !HudActions::KeyName("cam_save_" + id).empty();
			}
			slots[SLOTS] = {{"px", 10.0f}};
			previous = Now();
			const auto before = previous;
			Restore(Saved());
			ok = ok && slots.contains(SLOTS) && slots.at(SLOTS).at("px") == 10.0f && !previous.empty() && previous == before;
			Previous();
			ok = ok && previous.empty();
			Restore(saved);
			LOG("[PL19] 19-026 saved positions %s", ok ? "ok" : "FAIL");
		}
	}
	bool testDone = false;
	int Slot() const {
		const auto v = Arg(0);
		const auto* s = std::get_if<std::string>(&v);
		return s != nullptr ? std::atoi(s->c_str()) : static_cast<int>(ArgNumber(0));
	}
	static State Now() { return M::CameraState().state; }
	void Remember() {
		history.push_back(Now());
		if (history.size() > BACK) history.erase(history.begin());
	}
	void Go(const State& state) const { Input::SetCamera(state, Glide(GLIDE)); }
	// C-9: a saved view at once, then (outside the free camera) its turn eases back to north and the zoom's angle, as
	// the original's restore
	void SetView(State state) const {
		if (M::CameraState().name == "kardashev") {
			// A saved view is an explicit jump, even if the wheel is gliding away
			// from that exact width. Its cached eye distance can lag by a frame.
			if (state.contains("zoom")) {
				state.erase("dist");
				state["restoreView"] = 1.0f;
			}
			if (!Truthy("cam_free")) state["revert"] = 1.0f;
		}
		Input::SetCamera(state, 0.0f);
	}
	void Jump(const State& state) {
		Remember();
		SetView(state);
	}
	void Back() {
		if (history.empty()) return;
		Go(history.back());
		history.pop_back();
	}
	// C-9: back to the view before the last bookmark recall, once
	void Previous() {
		if (previous.empty()) return;
		Remember();
		SetView(std::exchange(previous, {}));
	}
	// C-9: the whole playable area at once (north up, the far angle, its middle, the furthest zoom); again, the view before
	void Wide() {
		if (!wide.empty()) return SetView(std::exchange(wide, {}));
		wide = Now();
		Remember();
		if (M::CameraState().name == "kardashev") return Input::SetCamera({{"wide", 1.0f}}, 0.0f);
		constexpr float kOutFactor = 1.15f, kDownPitch = 2.677f;         // DESIGN: the stock camera's
		const auto map = Input::MapSize();
		auto c = wide;
		c["px"] = map.x * 0.5f;            // DESIGN: the middle
		c["pz"] = map.z * 0.5f;            // DESIGN: the middle
		c["py"] = U::Height(c["px"], c["pz"]);
		c["dist"] = c["height"] = std::max(map.x, map.z) * kOutFactor;
		if (M::CameraState().name == "spring") {
			c["rx"] = kDownPitch;
			c["ry"] = 0.0f;
		}
		Go(c);
	}

	// ---- saved games: one line a state, "kind n key=value ..." ----
	static void Line(std::ostringstream& out, const char* kind, int n, const State& state) {
		out << kind << ' ' << n;
		for (const auto& [key, v]: state) out << ' ' << key << '=' << HudKit::Number(v, "%.9g");
		out << '\n';
	}
	std::string Saved() const {
		std::ostringstream out;
		for (const auto& [n, state]: slots) Line(out, "slot", n, state);
		for (const auto& state: history) Line(out, "back", 0, state);
		for (const auto& state: list.saved) Line(out, "list", 0, state);
		if (list.cursor != 0) out << "cursor " << list.cursor << '\n';
		if (!previous.empty()) Line(out, "previous", 0, previous);
		if (!wide.empty()) Line(out, "wide", 0, wide);
		if (ranges) out << "ranges 1\n";   // PARITY: the military overlay starts off
		return out.str();
	}
	void Restore(const std::string& text) {
		slots.clear();
		history.clear();
		list = {};
		wide.clear();
		previous.clear();
		ranges = false;
		std::istringstream in(text);
		for (std::string line; std::getline(in, line);) {
			std::istringstream row(line);
			std::string kind, field;
			int n = 0;
			row >> kind >> n;
			State state;
			while (row >> field) if (const auto eq = field.find('='); eq != std::string::npos) state[field.substr(0, eq)] = std::strtof(field.c_str() + eq + 1, nullptr);
			if (kind == "slot") slots[n] = state;
			else if (kind == "back") history.push_back(state);
			else if (kind == "list") list.Add(std::move(state));
			else if (kind == "cursor" && n >= 0) list.cursor = static_cast<size_t>(n);
			else if (kind == "previous") previous = std::move(state);
			else if (kind == "wide") wide = state;
			else if (kind == "ranges") ranges = n == 1;
		}
	}

	// ---- REQ UI-139 v2: letting Shift go ends the armed mode only when a queued order was given in the hold ----
	int Given(bool unit) {
		constexpr int TEAM = 2;            // DESIGN: argument place
		if (!unit || static_cast<int>(ArgNumber(TEAM)) == M::MyTeam())
			Note(Args() > 0 ? static_cast<int>(ArgNumber(Args() - 1)) : 0, !unit);
		return unit ? 0 : Answer(false);
	}
	void Note(int options, bool click) {
		if (hold.Issued(U::ActiveId().value_or(0), U::Keys().shift, (options & Input::SHIFT) != 0, click)) Input::Disarm();
	}
	// the native input's own orders (formation drags and clicks, build sites) reach no CommandNotify: they are clicks too
	static inline InputView* self = nullptr;
	static void NativeGiven(unsigned char options) { if (self != nullptr) self->Note(options, true); }
	void ObserveHold(bool shift) {
		if (hold.Sample(U::ActiveId().value_or(0), shift)) Input::Disarm();
	}

	// ---- range rings ----
	void Looks() {                         // the colours of the scheme in use
		const bool proposed = M::Config("HudRingScheme") != "0";
		looks.clear();
		for (const auto& s: I::RING_STYLES) looks[s.role] = {I::RgbOf(proposed ? s.now : s.old), s.width, s.on, s.period};
	}
	struct Look { I::Rgb colour; float alpha, width; };
	// Records a ring (and its minimum-range edge, least > 0) for this frame; DrawRings draws them. The member `layer`
	// says which merged layer it joins (requirements/ui/RANGE-RINGS-MERGE.md).
	bool Ring(const U::Spot& p, float r, const Look& look, const std::string& role, const std::string& name, bool interceptor = false,
			float least = 0.0f, float leastWidth = 0.0f) {
		const auto filter = I::FilterOf(role, interceptor);
		if (!placing && !filters.Shown(filter)) return false;
		if (combined && layer == OTHERS && !I::Intel(filter)) return false;   // Combined draws those units
		I::RangeRing g{p.x, p.z, r, look.alpha, role, name, filter};
		const float weight = looks[role].width;
		g.inner = least;
		g.colour = look.colour;
		g.width = look.width * weight;
		g.innerWidth = leastWidth * weight;
		g.layer = !placing && I::Intel(filter) && filters.Merged(filter) ? -1 : layer;      // the combined intel section is drawn once, by Merged
		g.alone = alone;
		g.step = shade;
		g.unit = owner;
		drawn.push_back(std::move(g));
		return true;
	}
	static U::Spot OnCircle(float x, float z, float r, float a) {
		const float px = x + std::cos(a) * r, pz = z + std::sin(a) * r;
		return {px, U::Height(px, pz) + LIFT, pz};
	}
	// a piece of a ring, from..to radians, dashed by the ring's own segment count so a merged arc keeps the dashes in place
	void Arc(const I::RangeRing& g, float r, float from, float to, float width, I::RingStep step) {
		const auto& style = looks[g.role];
		const auto c = I::Shade(g.colour, step);
		const float part = 2.0f * std::numbers::pi_v<float> / SEGMENTS;   // DESIGN: a turn
		const int first = static_cast<int>(std::floor(from / part)), last = static_cast<int>(std::ceil(to / part));
		for (const bool shadow: {true, false}) {
			const bool build = g.role == "build";   // first-minute 12: build reach has a wider, full dark edge
			glLineWidth(shadow ? width + (build ? BUILD_SHADOW : SHADOW_WIDTH) : width);
			if (shadow) glColor4f(0.0f, 0.0f, 0.0f, g.alpha * (build ? 1.0f : SHADOW_SHARE));
			else glColor4f(c[0], c[1], c[2], g.alpha);   // DESIGN: red, green, blue
			glBegin(GL_LINES);
			for (int i = first; i < last; ++i) if (I::Dashed(style, i)) {
				const auto a = OnCircle(g.x, g.z, r, std::max(from, i * part)), b = OnCircle(g.x, g.z, r, std::min(to, (i + 1) * part));
				glVertex3f(a.x, a.y, a.z);
				glVertex3f(b.x, b.y, b.z);
			}
			glEnd();
		}
	}
	void Whole(size_t i, I::RingStep step) {
		const auto& g = drawn[i];
		constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
		I::WholeRingEdges(labelEdges, i, g);
		Arc(g, g.r, 0.0f, TURN, g.width, step);
		if (g.inner > 0.0f) Arc(g, g.inner, 0.0f, TURN, g.innerWidth, step);
	}
	// PARITY (the original's range renderer): every ring of one kind in one layer is one shape; only its outline shows
	void DrawRings() {
		std::map<std::pair<std::string, int>, std::vector<size_t>> layers;
		for (size_t i = 0; i < drawn.size(); ++i) {
			const auto& g = drawn[i];
			if (g.layer == 0) Whole(i, g.step);
			else if (g.layer > 0) layers[{g.filter, g.layer}].push_back(i);
		}
		const int rate = configHandler->GetInt("KT1RingOutlineRate");
		std::erase_if(kept, [&](const auto& k) { return rate <= 0 || !layers.contains(k.first); });
		std::vector<I::RingBand> bands;
		std::vector<int> owners;
		for (const auto& [key, rings]: layers) {
			bands.clear();
			for (const size_t i: rings) bands.push_back({drawn[i].x, drawn[i].z, drawn[i].inner, drawn[i].r});
			std::vector<I::RingEdge> edges;
			{
				const Prof::ScopeTimer timer("KT1::Rings::Outline");
				if (rate <= 0) edges = I::LayerEdges(bands);
				else {
					owners.clear();
					for (const size_t i: rings) owners.push_back(drawn[i].unit);
					// what was just selected shows at once; the overlay's other units come and go with the view and can wait
					edges = kept[key].Edges(bands, owners, HudKit::Now(), 1.0f / static_cast<float>(rate), key.second == SELECTED);
				}
			}
			for (const auto& e: edges) {
				labelEdges.push_back({rings[e.band], e.inner, e.from, e.to});
				const auto& g = drawn[rings[e.band]];
				Arc(g, e.inner ? g.inner : g.r, e.from, e.to, e.inner ? g.innerWidth : g.width, g.step);
			}
		}
		for (size_t i = 0; i < drawn.size(); ++i)
			if (drawn[i].alone && drawn[i].layer >= 0) Whole(i, I::RingStep::Hovered);   // the hovered unit on top
	}
	void Merged() {
		const float width = I::RingWidth(MERGED_WIDTH, ZoomNow().iconAlpha);
		if (!filters.Has("+intel")) return;
		std::vector<const I::RangeRing*> rings;
		float alpha = 0.0f;
		auto step = I::RingStep::Overlay;
		for (const auto& g: drawn) if (g.layer < 0) {
			rings.push_back(&g);
			alpha = std::max(alpha, g.alpha);
			step = std::max(step, g.step);
		}
		const auto arcs = I::Outline(rings);
		for (const auto& a: arcs) {
			const size_t i = static_cast<size_t>(rings[a.source] - drawn.data());
			labelEdges.push_back({i, false, a.from, a.to});
		}
		const auto c = I::Shade({0.3f, 0.8f, 1.0f}, step);   // DESIGN (UI-GAP-017 R3)
		for (const bool shadow: {true, false}) {
			glLineWidth(shadow ? width + SHADOW_WIDTH : width);
			if (shadow) glColor4f(0.0f, 0.0f, 0.0f, alpha * SHADOW_SHARE);
			else glColor4f(c[0], c[1], c[2], alpha);    // DESIGN: red, green, blue
			for (const auto& a: arcs) {
				const int n = std::max(2, static_cast<int>(std::ceil((a.to - a.from) / (2.0f * std::numbers::pi_v<float>) * SEGMENTS)));   // DESIGN: at least two parts
				glBegin(GL_LINE_STRIP);
				for (int i = 0; i <= n; ++i) {
					const auto p = OnCircle(a.x, a.z, a.r, a.from + (a.to - a.from) * static_cast<float>(i) / static_cast<float>(n));
					glVertex3f(p.x, p.y, p.z);
				}
				glEnd();
			}
		}
	}
	void Weapons(const U::Def& d, const U::Spot& p, float alpha, float width, int unit = -1) {
		for (const auto& w: Input::RangesOf(d.id, unit)) {
			const auto& c = looks[w.role].colour;
			const Look look{d.Structure() ? I::Mixed(c, looks["defence"].colour) : c, WEAPON * alpha, width};
			if (!Ring(p, w.range, look, w.role, d.title, w.interceptor, w.least, I::InnerWidth(width))) continue;
			++weapons;
		}
		if (const float shield = I::ShieldRingRadius(d); shield > 0.0f
			&& Ring(p, shield, {looks["defence"].colour, WEAPON * alpha, width}, "defence", d.title)) ++weapons;
	}
	// PARITY:UI2b (faf-re RangeRenderer.cpp:92-115, 368-412, 1612-1619): the combined military ring is one more layer over the
	// finished units in view, the selected ones too, inner edges included; the selected and the hovered unit keep their own
	// rings, which it never replaces (:528-544, 595).
	void Combined(const U::Def& d, const U::Spot& p, float alpha, float width, int unit) {
		auto reach = Input::ReachOf(d.id, unit);
		reach.build = BuildReach(d);
		const auto band = I::CombinedRing(filters, Input::RangesOf(d.id), reach, I::ShieldRingRadius(d) > 0.0f);
		if (band.range <= 0.0f) return;
		I::RangeRing g{p.x, p.z, band.range, WEAPON * alpha, "mil", d.title, "mil"};
		g.inner = band.least;
		g.colour = {1.0f, 0.45f, 0.25f};   // DESIGN (UI-GAP-017 R3)
		g.width = width;
		g.innerWidth = I::InnerWidth(width);
		g.layer = OTHERS;
		g.unit = unit;
		drawn.push_back(std::move(g));
		++weapons;
	}
	static float BuildReach(const U::Def& d) {
		return I::BuildRingRadius(d, Input::BuildDistance(d.id), Input::ReachSide(d.id));
	}
	Core::IntelCoverage::RingRadii IntelOf(const U::Def& d) {
		const auto found = intelOf.find(d.id);
		if (found != intelOf.end()) return found->second;
		const auto i = Core::HudKit::IntelOf(d, {});
		const float jam = d.Param("spc_jam_enhancement").empty() ? d.Number("spc_jam_radius").value_or(0.0f) : 0.0f;
		return intelOf[d.id] = {i.radar, i.sonar, i.omni, i.stealthRadar, i.stealthSonar, i.cloakField, jam};
	}
	void Sources(const U::Def& d, const U::Spot& p, float alpha, float width, int unit = -1) {
		const auto live = unit >= 0 ? Input::LiveRadii(unit) : std::nullopt;
		if (!live && unit >= 0 && Input::Switchable(d.id) && !Input::Active(unit)) return;
		const auto i = live ? *live : IntelOf(d);
		const std::pair<const char*, float> rows[] = {{"radar", i.radar}, {"sonar", i.sonar}, {"omni", i.omni}, {"stealth_radar", i.stealthRadar},
			{"stealth_sonar", i.stealthSonar}, {"cloak_field", i.cloak}, {"jam", i.jam}};
		for (const auto& [role, r]: rows)
			if (r > 0 && Ring(p, r * Core::HudKit::ELMOS_PER_MU, {looks[role].colour, alpha, width}, role, d.title)) ++intel;
	}
	// which layer the next rings join and their shade: the selection merges, the hovered unit is drawn whole
	void Join(bool selected, bool hovered) {
		shade = selected ? I::RingStep::Selected : hovered ? I::RingStep::Hovered : I::RingStep::Overlay;
		layer = selected ? SELECTED : hovered ? 0 : OTHERS;
		alone = selected && hovered;
	}
	void Draw(const std::string& text) {
		KT1::minimapWeaponRings = !hidden && Truthy("minimaprings");
		drawn.clear();
		labelEdges.clear();
		weapons = intel = 0;
		if (hidden) return;
		filters = {text};   // the selection-only path also consumes the current filters
		const auto scope = I::ScopeOf(filters, ranges, M::Config("HudRingsOnSelect") == "0", Truthy("intelall"));
		if (!scope.Any()) return;
		combined = scope.overlay && filters.Has("+mil");
		// sorted ids, not sets: the selection can be thousands of units, every frame
		const auto tidy = [](std::vector<int>& ids) {
			std::sort(ids.begin(), ids.end());
			ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		};
		const auto in = [](const std::vector<int>& ids, int u) { return std::binary_search(ids.begin(), ids.end(), u); };
		std::vector<int> selected;
		if (scope.selected) for (const int u: M::Selection()) if (ranges || Input::SameAllyTeam(u)) selected.push_back(u);
		tidy(selected);
		const auto m = Input::Mouse();
		int hovered = -1;
		if (scope.hovered && !HudKit::OverHud())
			if (const auto t = Input::TraceAt(m.x, m.y); t.kind == Input::Hit::Unit && I::HoverRange(M::MyTeam(), U::TeamOf(t.id))) hovered = t.id;
		auto units = selected;
		if (hovered >= 0) units.push_back(hovered);
		if (scope.all) for (const int u: Input::AlliedInView()) units.push_back(u);
		tidy(units);
		const auto zoom = ZoomNow();
		const float alpha = I::RingAlpha(zoom.iconAlpha);
		const float width = I::RingWidth(WEAPON_WIDTH, zoom.iconAlpha);
		for (const int u: units) {
			const bool picked = in(selected, u);
			const auto seen = U::Seen(u);
			if (!I::OverlayRange(picked || u == hovered, seen.beingBuilt)) continue;
			const auto* d = U::Find(seen.def);
			const auto p = HudSites::Place(L, u);
			if (d == nullptr || !p) continue;
			Join(picked, u == hovered);
			owner = u;
			Weapons(*d, *p, alpha, width, u);
			const float reach = BuildReach(*d);
			if (reach > 0.0f && Ring(*p, reach, {looks["build"].colour, std::max(WEAPON, alpha) * alpha, I::RingWidth(BUILD_WIDTH, zoom.iconAlpha)}, "build", d->title)) ++weapons;
		}
		// PARITY (faf-re RangeRenderer::Render, the visible profiles over GetArmyUnitsInFrustum): the overlay draws the weapon
		// ranges of every own unit in view; port 18-060 weaponsall adds the allies'
		if (scope.overlay) for (const int u: Input::AlliedInView()) {
			if (U::TeamOf(u) != M::MyTeam() && !Truthy("weaponsall")) continue;
			const auto seen = U::Seen(u);
			const auto* d = in(units, u) || !I::OverlayRange(false, seen.beingBuilt) ? nullptr : U::Find(seen.def);
			const auto p = d == nullptr ? std::nullopt : HudSites::Place(L, u);
			Join(false, false);
			if (!p) continue;
			owner = u;
			Weapons(*d, *p, alpha, width, u);
			// the build range profile is asked over the units in view like the others (RangeRenderer.cpp:1612-1619)
			if (const float reach = BuildReach(*d); reach > 0.0f
				&& Ring(*p, reach, {looks["build"].colour, WEAPON * alpha, I::RingWidth(BUILD_WIDTH, zoom.iconAlpha)}, "build", d->title)) ++weapons;
		}
		if (combined) for (const int u: Input::AlliedInView()) {
			if (U::TeamOf(u) != M::MyTeam() && !scope.all && !Truthy("weaponsall")) continue;
			const auto seen = U::Seen(u);
			const auto* d = I::OverlayRange(false, seen.beingBuilt) ? U::Find(seen.def) : nullptr;
			const auto p = d == nullptr ? std::nullopt : HudSites::Place(L, u);
			if (p) Combined(*d, *p, alpha, I::RingWidth(MERGED_WIDTH, zoom.iconAlpha), u);
		}
		auto sources = units;
		if (scope.intelAll) {
			for (const int u: Input::AlliedInView()) sources.push_back(u);
			tidy(sources);
		}
		for (const int u: sources) {
			const bool picked = in(selected, u), own = picked || u == hovered;
			const auto seen = U::Seen(u);
			const auto* d = Input::SameAllyTeam(u) ? U::Find(seen.def) : nullptr;
			const auto p = d == nullptr ? std::nullopt : HudSites::Place(L, u);
			if (!p || seen.beingBuilt) continue;
			const float intelWidth = I::RingWidth(own ? INTEL_WIDTH : INTEL_WIDTH_FAINT, zoom.iconAlpha);
			Join(picked, u == hovered);
			owner = u;
			Sources(*d, *p, (own ? INTEL_BRIGHT : INTEL_FAINT) * alpha, intelWidth, u);
		}
		owner = -1;
		if (scope.preview) Preview(m, alpha, width);
		const Prof::ScopeTimer timer("KT1::Rings::Draw");   // the outline in it, the gathering above not
		DrawRings();
		if (!filters.text.empty()) Merged();
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}
	// the structure being placed shows its own ranges at the placement point
	void Preview(const Input::Pointer& m, float alpha, float width) {
		const int id = U::ActiveId().value_or(0);
		const auto* d = id < 0 ? U::Find(-id) : nullptr;
		const auto p = d == nullptr ? std::nullopt : Input::GroundAt(m.x, m.y);
		if (!p) return;
		layer = 0;
		alone = false;
		shade = I::RingStep::Overlay;      // PARITY:UI19 rangeoverlayparams.lua NormalColor (multifunction.lua), faf-re RangeRenderer.cpp:566
		placing = true;                    // PARITY (faf-re RangeRenderer.cpp:568-623): every ring it has, each on its own, whatever the filters say
		Weapons(*d, *p, alpha, width);
		// PARITY:UI2b an engineering station's reach too: the same profiles over the placed structure (faf-re RangeRenderer.cpp:1550-1551)
		if (const float reach = BuildReach(*d); reach > 0.0f)
			Ring(*p, reach, {looks["build"].colour, alpha, I::RingWidth(BUILD_WIDTH, ZoomNow().iconAlpha)}, "build", d->title);
		Sources(*d, *p, INTEL_BRIGHT * alpha, width);
		placing = false;
	}
	void Label() {                         // UI-GAP-017 R4
		if (hidden || drawn.empty()) return;
		const auto m = Input::Mouse();
		const auto p = Input::GroundAt(m.x, m.y);
		const auto* g = p ? I::RingAt(drawn, labelEdges, p->x, p->z) : nullptr;
		if (g == nullptr) return;
		const bool build = g->role == "build";
		const float size = build ? BUILD_LABEL : LABEL;
		HudDraw::Text(LabelOf(*g), m.x + LABEL_OFF, m.y + LABEL_OFF, size, build ? HudDraw::Rgba{1.0f, 0.92f, 0.55f, 1.0f} : HudDraw::Rgba{1.0f, 1.0f, 1.0f, 1.0f});   // outlined text
		HudDraw::End();
	}

	std::map<int, State> slots;
	std::vector<State> history;
	I::CameraPositions<State> list;
	State wide, previous;
	bool ranges = false;   // Ctrl+O: the military overlay, off as in the original
	I::OrderHold hold;
	std::map<std::string, I::RingLook> looks;
	std::map<int, Core::IntelCoverage::RingRadii> intelOf;
	std::vector<I::RangeRing> drawn;       // this frame's
	std::vector<I::RingEdge> labelEdges;   // same lifetime, indices into drawn
	static constexpr int SELECTED = 1, OTHERS = 2;   // the merged layers: the selection, and every other unit's (the all-units options)
	int layer = 0;                         // the layer Ring puts the next rings in
	int owner = -1;                        // the unit they belong to
	std::map<std::pair<std::string, int>, I::KeptOutline> kept;   // KT1RingOutlineRate: a layer's
	bool alone = false;
	I::RingStep shade = I::RingStep::Overlay;   // and their shade
	bool combined = false;                 // the overlay is on with one ring for the military section
	bool placing = false;                  // the next rings are the structure's at the cursor
	I::Filters filters;
	int weapons = 0, intel = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(InputView, 8309, InputView)

} // namespace KT1
