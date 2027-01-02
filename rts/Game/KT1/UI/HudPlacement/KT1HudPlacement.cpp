/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Row, rectangle and template placement of structures with its site ghosts (code/LuaUI/Widgets/hud_placement.lua) and the
// placement outlines (gfx_build_grid.lua). Step argument: the order lines are off (which cursor colour file is in use). The
// widgets forward the mouse, Esc and the draw call-ins, and report whether icons are shown.

#include "Game/KT1/Core/EconomyRules/Adjacency.h"
#include "Game/KT1/Core/HudPlacement/SiteOrders.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <map>
#include <tuple>

namespace KT1 {
namespace {

namespace H = HudSites;
namespace M = HudMatch;
namespace P = Core::HudPlacement;
namespace U = HudUnits;

constexpr char NAME[] = "HudPlacement";
constexpr float REFRESH = 0.25f;          // DESIGN: seconds between scans of my structures in view
constexpr float MODEL_ALPHA = 0xD8 / 255.0f;   // the ghost model, as the original (faf-re ghost alpha 0xD8, ~0.85)
constexpr int LEFT = 1, MIDDLE = 2, RIGHT = 3;        // DESIGN: the engine's mouse buttons
constexpr int ESCAPE = 27;                // DESIGN: the key code

class HudPlacement final: public HudKit::Panel {
public:
	HudPlacement(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_placement.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-48, {   // DESIGN: the widget's layer
			{"lua", "placement", ""},
			{"step", "", "", {"hudOrderLines.off"}},
			{"on", "selection", "selection"},
			{"action", "rotate_right", "rotate", {"=inc"}},
			{"action", "rotate_left", "rotate", {"=dec"}},
			{"action", "build_spacing_inc", "spacing", {"=1"}},
			{"action", "build_spacing_dec", "spacing", {"=-1"}},
			{"callin", "MousePress", "down", {"hudPlacement.OverMap"}},
			{"callin", "MouseMove", "move"},
			{"callin", "MouseRelease", "release"},
			{"callin", "KeyPress", "key"},
			{"callin", "DrawWorld", "world"},
			{"callin", "DrawScreen", "hint"},
			{"shutdown", "", "shutdown", {"hudOrderLines.off"}},
			{"api", "hudPlacement.Dragging", "dragging"},
			{"api", "hudPlacement.Contacts", "contacts"},
			{"api", "hudPlacement.Stamp", "stamping"},
		}};
	}
	void Taken() override {
		drag.reset();
		stamp.reset();
		shown = false;
		rangeHidden.reset();
		previewHidden.reset();
		scanned.reset();
	}
	void Update(float) override {
		CheckStamp();
		KeepFacing();
		const int active = Armed();
		if (drag && drag->def != active) drag.reset();
		const bool armed = active != 0;
		EngineRange(armed);
		EnginePreview(armed);
		hover.reset();
		if (hidden) shown = false;
		else {
			Redrag();
			View(Pointer());
		}
		if (drag && U::Mouse().right) Cancel();
		if (stamp && stamp->from && U::Mouse().right) stamp.reset();
		Refused();
	}
	int Event(const std::string& name) override {
		if (name == "press") return Answer(Press(Ground(), static_cast<int>(ArgNumber(2)), ArgBool(3), ArgBool(4)));   // DESIGN: argument place
		if (name == "down") {                      // the call-in: over the overview map, x, y, the button
			enum Place { MAP, X, Y, BUTTON };      // DESIGN: argument places
			return Answer(Press(Ground(X), static_cast<int>(ArgNumber(BUTTON)), HudKit::OverHud(), ArgBool(MAP)));
		}
		if (name == "move") {
			if (stamp && stamp->from) MoveStamp(Ground());
			else if (drag) MoveTo(Ground(), U::Keys().alt);
		} else if (name == "release") {
			const bool stamping = stamp && stamp->from;
			if ((!drag && !stamping) || static_cast<int>(ArgNumber(2)) != LEFT) return 0;                       // DESIGN: argument place
			if (stamping) FinishStamp(Ground());
			else Finish(Ground());
			return Answer(true);
		} else if (name == "key") {
			if (static_cast<int>(ArgNumber(0)) != ESCAPE || (!stamp && !drag)) return 0;
			if (stamp) stamp.reset();
			else Cancel();
			return Answer(true);
		} else if (name == "dragging") return Answer(drag.has_value());
		else if (name == "stamping") return Answer(stamp.has_value());
		else if (name == "armstamp") ArmStamp();
		else if (name == "selection") Selected();
		else if (name == "shown") return PushShown();
		else if (name == "contacts") {
			lua_newtable(L);
			int count = 0;
			if (gridShown) for (const auto& o: existing) {
				if (o.look != P::Look::ELIGIBLE) continue;
				lua_pushinteger(L, o.unit);
				lua_rawseti(L, -2, ++count);   // DESIGN: return the highlighted units
			}
			return 1;
		}
		else if (name == "hover") {
			if (!hover) return 0;
			for (const float v: {hover->x, hover->y, hover->z}) lua_pushnumber(L, v);
			return 3;                                                                  // DESIGN: results
		} else if (name == "spacing") Call("Spring.SetBuildSpacing", {std::max(0.0f, static_cast<float>(H::Spacing()) + ArgNumber(0))});
		else if (name == "rotate") {
			if (stamp) TurnStamp(ArgString(0) == "inc" ? 1 : 3);
			else Command("buildfacing " + ArgString(0));
		}
		else if (name == "shutdown") {             // LuaUI ends: the engine's own preview and range again
			EngineRange(false);
			EnginePreview(false);
		} else if (name == "grid") Grid();
		else if (name == "world") World();
		else if (name == "hint") Hint();
		else if (name == "outlines" && gridShown) {
			for (const auto& o: existing) H::DrawOutline(o.x, o.z, o.size, o.look);
			for (const auto& o: outlined) H::DrawOutline(o.x, o.z, o.size, o.look);
			H::DrawEnd();
		}
		return 0;
	}

private:
	using Sites = std::vector<H::Site>;
	struct Gesture { int def = 0; P::Point a; Sites sites; };
	struct Part { int def = 0, facing = 0; float x = 0, z = 0; };
	struct Stamp { std::vector<Part> parts; std::optional<P::Point> from; P::Point to; Sites sites; };   // from: where the button went down
	struct Outline { float x = 0, z = 0; P::Size size; P::Look look = P::Look::VALID; int unit = 0; bool mobile = false; };

	int Answer(bool v) const {
		lua_pushboolean(L, v);
		return 1;
	}
	static int Armed() {
		const auto id = U::ActiveId();
		return id && *id < 0 ? -*id : 0;
	}
	static std::optional<P::Point> At(float x, float y) {
		const auto at = U::Ground(static_cast<int>(x), static_cast<int>(y));
		return at ? std::optional<P::Point>({at->x, at->z}) : std::nullopt;
	}
	static std::optional<P::Point> Pointer() {
		const auto m = U::Mouse();
		return At(m.x, m.y);
	}
	std::optional<P::Point> Ground(int first = 0) const { return At(ArgNumber(first), HudKit::ViewSize().height - 1.0f - ArgNumber(first + 1)); }

	float Gap() const {
		return (ProfileIs("buildskirt", true) ? H::Cell() : 0.0f) + static_cast<float>(H::Spacing()) * P::SPACING_STEP;
	}
	void Judge(H::Site& s, H::Selected& selected, P::Size size, const std::vector<P::Builder>& reach, P::Laid laid) const {
		s.verdict = H::Check(L, s, selected);
		P::CheckReach(s.verdict, {s.x, s.z}, size, reach, laid);
	}
	Sites Row(int def, P::Point a, P::Point b, bool rect) const {
		const int facing = H::Facing();
		const auto reach = H::Reach(L, def);
		const auto size = H::PlaceSize(def, facing);
		H::Selected selected;
		const auto first = H::Snap(def, a.x, a.z, facing), last = H::Snap(def, b.x, b.z, facing);
		Sites out;
		const auto* d = U::Find(def);
		for (const auto& p: P::Layout({first.x, first.z}, {last.x, last.z}, rect, H::Pitch(def, facing, Gap()), d && P::RowAllowed(*d))) {
			out.push_back(H::Snap(def, p.x, p.z, facing));
			Judge(out.back(), selected, size, reach, P::Laid::BY_KIND);
		}
		H::Reserve(out);
		return out;
	}
	// Saved layouts start at the first structure. Keep subsequent parts relative
	// to its snapped centre, even when the parts use different grid sizes.
	P::Point StampAnchor(P::Point p) const {
		if (stamp->parts.empty()) return p;
		const auto& e = stamp->parts.front();
		if (e.x != 0.0f || e.z != 0.0f) return p;
		const auto s = H::Snap(e.def, p.x, p.z, (e.facing + stampTurns) & 3);
		return {s.x, s.z};
	}
	// a whole template at every place, in the order the builders get them
	Sites StampSites(const std::vector<P::Point>& places) const {
		std::map<int, std::vector<P::Builder>> reach;
		H::Selected selected;
		Sites out;
		for (const auto& place: places) {
			const auto p = StampAnchor(place);
			for (const auto& e: stamp->parts) {
				const auto offset = P::TurnOffset({e.x, e.z}, stampTurns);
				const int facing = (e.facing + stampTurns) & 3;
				out.push_back(H::Snap(e.def, p.x + offset.x, p.z + offset.z, facing));
				if (!reach.contains(e.def)) reach.emplace(e.def, H::Reach(L, e.def));
				Judge(out.back(), selected, H::PlaceSize(e.def, facing), reach.at(e.def), P::Laid::AS_TEMPLATE);
			}
		}
		H::Reserve(out);
		return out;
	}
	Sites StampRun(P::Point a, P::Point b) const {
		std::vector<P::Spot> parts;
		for (const auto& e: stamp->parts) parts.push_back({P::TurnOffset({e.x, e.z}, stampTurns), H::Pitch(e.def, (e.facing + stampTurns) & 3, 0.0f)});
		return StampSites(P::TemplateCopies(StampAnchor(a), StampAnchor(b), P::Bounds(parts)));
	}

	// one order a valid site; false: nothing issued
	bool Issue(const Sites& sites) {
		const bool append = U::Keys().shift;
		const auto builders = H::Builders(L);
		if (P::IssueSites(sites, builders, append, H::CanBuild, [&](const std::vector<int>& units, const H::Site& s, bool shift) {
			U::Give(L, units, -s.def, {s.x, s.y, s.z, static_cast<float>(s.facing)}, shift ? U::SHIFT : U::NONE);
		})) return true;
		std::string why;
		for (const auto& s: sites) if (!s.verdict.reason.empty()) { why = s.verdict.reason; break; }
		Call("WG.sound.UI", {std::string("denied")});
		Call("Spring.Echo", {"[HUD] cannot build here: " + (why.empty() ? std::string("no site") : why)});
		return false;
	}
	void Disarm() { Call("Spring.SetActiveCommand", {-1.0f}); }

	void CheckStamp(bool issued = false) {
		if (stamp && stamp->from && U::ActiveId().value_or(0) == 0) return;   // Shift may come up while the button is down
		if (stamp && !stampHold.Keep(U::Keys().shift, issued, U::ActiveId().value_or(0) != 0)) stamp.reset();
	}
	bool Press(const std::optional<P::Point>& p, int button, bool overHud, bool overMap) {
		CheckStamp();
		if (button == RIGHT && overMap && (stamp || Armed() != 0)) {   // as on the ground: it puts the building away, and is no order there
			stamp.reset();
			Cancel();
			return true;
		}
		if (stamp && !overHud && !overMap) {
			if (button == MIDDLE) {
				if (!ProfileIs("tplrotate", true)) return false;
				TurnStamp(3);   // 17-034: the middle click maps (x,z) to (-z,x)
				return true;
			}
			if (button != LEFT) stamp.reset();
			else if (p) {                            // BP1d: the order goes out on the release (faf-re UiRuntimeTypes.cpp:8811, 21667)
				stamp->from = stamp->to = *p;
				stamp->sites = StampRun(*p, *p);
			}
			return true;
		}
		if (drag && button == RIGHT) {
			Cancel();
			return true;
		}
		const int def = Armed();
		if (button != LEFT || def == 0 || overHud || overMap || !p) return false;
		drag = Gesture{def, *p, Row(def, *p, *p, false)};
		return true;
	}
	void TurnStamp(int turns) {
		stampTurns = (stampTurns + turns) & 3;
		if (stamp->from) stamp->sites = StampRun(*stamp->from, stamp->to);
	}
	void MoveStamp(const std::optional<P::Point>& p) {
		if (!p) return;
		stamp->to = *p;
		stamp->sites = StampRun(*stamp->from, *p);
	}
	void FinishStamp(const std::optional<P::Point>& p) {
		const auto sites = StampRun(*stamp->from, p.value_or(stamp->to));
		stamp->from.reset();
		CheckStamp(Issue(sites));   // UI-GAP-006: a refused one stays
	}
	// the release reads the ground, Alt, the facing and the spacing afresh: what is shown follows them with the mouse still too
	void Redrag() {
		const auto p = drag || (stamp && stamp->from) ? Pointer() : std::nullopt;
		if (!p) return dragKey.reset();
		const DragKey key{p->x, p->z, U::Keys().alt, static_cast<int>(H::Facing()), static_cast<int>(H::Spacing())};
		if (dragKey == key) return;
		dragKey = key;
		if (drag) MoveTo(p, U::Keys().alt);
		else MoveStamp(p);
	}
	void MoveTo(const std::optional<P::Point>& p, bool rect) {
		if (p) drag->sites = Row(drag->def, drag->a, *p, rect);
	}
	void Finish(const std::optional<P::Point>& p) {
		const auto d = *drag;
		drag.reset();
		if (d.def != Armed()) return;   // a replacement mode must survive the old mouse release
		const auto sites = Row(d.def, d.a, p.value_or(d.a), U::Keys().alt);
		const bool done = Issue(sites);
		if (!(U::Keys().shift || (!done && sites.size() == 1))) Disarm();             // UI-GAP-006 R1: a single refused click stays armed
	}
	void Cancel() {
		drag.reset();
		Disarm();
	}
	void ArmStamp() {
		constexpr int FIELDS = 4;                                                     // DESIGN: def, dx, dz, facing
		stamp.reset();
		if (ArgNil(0)) return;
		Disarm();
		drag.reset();
		stamp.emplace();
		stampHold = {};
		stampTurns = 0;   // a new stamp starts as saved, independent of the last structure's facing
		for (int i = 0; !ArgNil(i); i += FIELDS)
			stamp->parts.push_back({static_cast<int>(ArgNumber(i)), static_cast<int>(ArgNumber(i + 3)), ArgNumber(i + 1), ArgNumber(i + 2)});   // DESIGN: argument places
	}

	// the sites shown this frame: the armed template's, the gesture's or the hovered one
	void View(const std::optional<P::Point>& p) {
		Sites list;
		const int def = Armed();
		shown = true;
		if (stamp) {
			if (stamp->from) list = stamp->sites;
			else if (p) list = StampSites({*p});
		} else if (drag) list = drag->sites;
		else if (def != 0 && p) {
			list = Row(def, *p, *p, false);
			hover = list.front();
		} else shown = false;
		entries.clear();
		P::SiteKeys keys;
		for (const auto& s: list) if (keys.First(s.def, s.facing, s.x, s.z)) entries.push_back(s);
	}
	int PushShown() const {
		if (!shown) return 0;
		lua_newtable(L);
		int n = 0;
		for (const auto& s: entries) {
			for (const float v: {static_cast<float>(s.def), static_cast<float>(s.facing), s.x, s.z, s.verdict.reason.empty() ? 0.0f : 1.0f}) {
				lua_pushnumber(L, v);
				lua_rawseti(L, -2, ++n);                                               // DESIGN: the table under the value
			}
		}
		return 1;
	}
	void Hint() {
		if (hidden || !shown || !hover || HudKit::OverHud()) return;
		const auto& v = hover->verdict;
		const auto& text = v.reason.empty() ? v.note : v.reason;
		if (text.empty()) return;
		const auto at = H::OnScreen(hover->x, H::DrawHeight(hover->def, hover->x, hover->z), hover->z);
		constexpr P::Colour warn{1.0f, 0.86f, 0.5f, 1.0f}, bad{1.0f, 0.56f, 0.5f, 1.0f};
		H::DrawLabel(text, at.x, at.y - 32.0f * Scale(), 13.0f * Scale(), v.reason.empty() ? warn : bad);
		H::DrawEnd();
	}
	void World() {
		if (hidden || !shown) return;
		for (const auto& s: entries) {
			auto c = P::OutlineColour(s.verdict.reason.empty() ? P::Look::VALID : P::Look::BLOCKED);
			c.a = MODEL_ALPHA;
			H::DrawModel(s, c);
		}
		H::DrawEnd();
	}

	// Edge contact brightens both skirts, including in a row or a template. UnitMarks handles economic links.
	static bool Contact(const Outline& site, const Outline& unit) {
		constexpr float HALF = 0.5f;   // DESIGN: half extents, in elmos
		return Core::EconomyRules::Adjacency::SideContact(site.x - unit.x, site.z - unit.z,
			site.size.w * HALF, site.size.h * HALF, unit.size.w * HALF, unit.size.h * HALF, P::SQUARE);
	}
	void Grid() {
		outlined.clear();
		gridShown = false;
		if (!shown || hidden || (Armed() == 0 && !drag && !stamp)) {
			existing.clear();
			scanned.reset();
			return;
		}
		if (ArgBool(0)) return;
		for (const auto& s: entries) {
			const auto at = H::SiteCentre(s.def, s.x, s.z, s.facing);
			outlined.push_back({at.x, at.z, H::SkirtSize(s.def, s.facing), s.verdict.reason.empty() ? P::Look::VALID : P::Look::BLOCKED});
		}
		if (outlined.empty()) return;
		gridShown = true;
		const float now = HudKit::Now();
		if (!scanned || now - *scanned >= REFRESH) {
			scanned = now;
			existing.clear();
			for (const auto& u: H::OwnInView(L)) {
				const auto size = H::SkirtSize(u.def, u.facing);
				const auto at = H::SiteCentre(u.def, u.x, u.z, u.facing);
				if (u.mobile && std::none_of(outlined.begin(), outlined.end(), [&](const Outline& s) {
					return P::NearbySkirt({s.x, s.z}, s.size, at, size);
				})) continue;
				existing.push_back({at.x, at.z, size, P::Look::EXISTING, u.unit, u.mobile});
			}
		}
		for (auto& unit: existing) {
			unit.look = P::Look::EXISTING;
			if (unit.mobile) continue;   // a nearby mobile skirt is not an adjacency partner
			for (auto& site: outlined) {
				if (site.look == P::Look::BLOCKED || !Contact(site, unit)) continue;
				site.look = unit.look = P::Look::ELIGIBLE;
			}
		}
	}

	// the quarter turn is kept per kind of structure (DESIGN)
	void KeepFacing() {
		const int now = Armed();
		if (now == kind) return;
		if (kind != 0) facings[kind] = H::Facing();
		kind = now;
		if (const auto f = facings.find(now); now != 0 && f != facings.end()) H::SetFacing(f->second);
	}
	void EnginePreview(bool hide) {
		if (previewHidden == hide) return;
		previewHidden = hide;
		Call("Spring.SetEngineBuildPreview", {!hide});
	}
	void EngineRange(bool hide) {
		if (rangeHidden == hide) return;
		rangeHidden = hide;
		std::string value = "0 0 0 0";
		if (!hide) {
			// RR-19: back to the colours in use (GlueOptions CommandColours), not always the first scheme's
			value = H::ColourOf(ArgBool(0) ? "LuaUI/config/cmdcolors_off.txt" : M::Config("HudRingScheme") != "0" ?
				"LuaUI/config/cmdcolors_hud_proposed.txt" : "LuaUI/config/cmdcolors_hud.txt", "rangeBuild");
			if (value.empty()) value = "0.3 1.0 0.3 0.4";
		}
		Call("Spring.LoadCmdColorsConfig", {"rangeBuild " + value});
	}
	// UI-GAP-006 R6: a refusal at the start of construction, one line each
	void Refused() {
		const float f = M::Float(M::TeamParam(L, M::MyTeam(), "build_refused_frame"), -1.0f);
		if (f < 0.0f || f == refusedAt) return;
		if (refusedAt >= 0.0f) Call("Spring.Echo", {"[HUD] build refused: " + M::String(M::TeamParam(L, M::MyTeam(), "build_refused"))});
		refusedAt = f;
	}

	// a lost unit ends neither the row being drawn nor the template in hand, as the engine keeps the building armed (KeepArmed)
	void Selected() {
		auto now = M::Selection();
		std::sort(now.begin(), now.end());
		if (!Core::Input::KeepArmed(chosen, now)) { stamp.reset(); drag.reset(); }
		chosen = std::move(now);
	}

	std::vector<int> chosen;                       // the selection of the last event, sorted
	using DragKey = std::tuple<float, float, bool, int, int>;
	std::optional<DragKey> dragKey;
	std::optional<Gesture> drag;
	std::optional<Stamp> stamp;
	P::StampHold stampHold;
	int stampTurns = 0;
	std::optional<H::Site> hover;
	Sites entries;
	std::vector<Outline> outlined, existing;
	std::map<int, int> facings;
	std::optional<bool> rangeHidden, previewHidden;
	std::optional<float> scanned;
	float refusedAt = -1.0f;
	int kind = 0;
	bool shown = false, gridShown = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudPlacement, 8006, HudPlacement)

} // namespace KT1
