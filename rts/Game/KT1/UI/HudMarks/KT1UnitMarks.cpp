/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Marks around units and on the ground, drawn in the widgets' own call-ins: adjacency links (gfx_adjacency_links.lua, REQ ECO-014),
// hover corner brackets (gfx_hover_brackets.lua, REQ UI-GAP-028 v2; a selected unit has the white reticle only), the assist target (gfx_assist_target.lua,
// REQ UI-153 v9 R17) and the combat cells (gfx_combat_markers.lua, owner decision D-Z3).

#include "Game/Camera.h"
#include "Game/KT1/Core/HudMarks/Marks.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GL/myGL.h"
#include "System/SpringMath.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <array>

#include "System/StringUtil.h"

#include <cmath>
#include <cstdlib>
#include <map>

namespace KT1 {
namespace {

namespace C = Core::HudMarks;
namespace M = HudMatch;
namespace U = HudUnits;
using Rgb = std::array<float, 3>;
using Relation = HudMarks::Relation;

constexpr float MU = 8.0f;                         // REQ OUT-0001: elmos a map unit
constexpr float GAP = 1.0f;                        // 09-002: exclusive tolerance in map units
constexpr float REFRESH = 0.5f;                    // DESIGN: seconds between structure scans while shown
constexpr float LINK_LIFT = 6.0f, ASSIST_LIFT = 4.0f;   // DESIGN: elmos above the ground
constexpr size_t MAX_LINKS = 400;                   // DESIGN
constexpr float BEAM_REFRESH = 1.0f;               // DESIGN: seconds between scans for the always-on beams
constexpr float BEAM_HEIGHT = 1400.0f;             // DESIGN: elmos of camera above ground up to which they show (21-024)
constexpr float ARM = 0.3f;                        // DESIGN: a corner's arm as a share of the side
constexpr int GHOST = -1;                          // DESIGN: the placed structure's id
constexpr float VIEW_RADIUS = 64.0f;               // DESIGN: elmos, a selected unit's on-screen test
constexpr float CELL = 512.0f, LIFE = 4.0f, HIT_CAP = 12.0f, RING_PX = 18.0f;   // DESIGN: elmos, seconds, hits, pixels
constexpr int MARKER_FROM = 4;                     // DESIGN (owner D-Z3): the zoom level combat cells show from
constexpr float CORNERS[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};   // DESIGN

// the brackets' values: gamedata/uihover_roster, else DESIGN numbers
struct Look {
	Rgb hover{120, 150, 190}, selected{40, 220, 230}, enemy{255, 120, 110}, neutral{240, 220, 40};   // DESIGN
	float scale = 0.8f, fallback = 2.0f, lift = 0.125f, thickness = 0.2f, least = 2.0f;              // DESIGN; lift in map units
};
Look ReadLook() {
	Look out;
	const auto* t = HudData::Table("gamedata/uihover_roster");
	const auto number = [&](const char* key, float& v) {
		if (const auto* n = t == nullptr ? nullptr : t->Find(key)) v = std::strtof(n->text.c_str(), nullptr);
	};
	const auto colour = [&](const char* key, Rgb& v) {
		constexpr float FULL = 255.0f;             // DESIGN: 8-bit colour
		const auto* n = t == nullptr ? nullptr : t->Find(key);
		for (size_t i = 0; i < v.size(); ++i) {
			if (n != nullptr && i < n->items.size()) v[i] = std::strtof(n->items[i].text.c_str(), nullptr);
			v[i] /= FULL;
		}
	};
	colour("hover_rgb", out.hover);
	colour("selected_rgb", out.selected);
	colour("enemy_rgb", out.enemy);
	colour("neutral_rgb", out.neutral);
	number("selection_scale", out.scale);
	number("fallback_extent_scale", out.fallback);
	number("lift", out.lift);
	out.lift = C::BracketLift(out.lift);
	number("thickness_fraction", out.thickness);
	number("thickness_min_px", out.least);
	return out;
}

C::Adjacent ReadAdjacent(int def) {
	C::Adjacent out;
	const auto* d = U::Find(def);
	if (d == nullptr || !d->immobile) return out;
	const auto n = [&](const char* key, float other) { return d->Number(key).value_or(other); };
	const auto sizes = [&](const char* key) { return Core::EconomyRules::Adjacency::ReadSizes(d->Param(key).c_str()); };
	out.gives.energy = sizes("adj_energy_production");
	out.gives.mass = sizes("adj_mass_production");
	out.gives.upkeep = sizes("adj_upkeep_energy");
	out.gives.buildEnergy = sizes("adj_build_energy");
	out.gives.buildMass = sizes("adj_build_mass");
	out.gives.reload = sizes("adj_reload");
	out.gives.reloadArtillery = n("adj_reload_artillery", 0.0f);
	out.getsEnergy = d->Param("adj_gets_energy") != "0";
	out.getsMass = d->Param("adj_gets_mass") != "0";
	out.productionEnergy = n("eco_production_energy", 0.0f);
	out.productionMass = n("eco_production_mass", 0.0f);
	out.upkeepEnergy = n("eco_upkeep_energy", 0.0f);
	// 09-001: use the simulation's builder flag. Assist stations spend resources with an empty build menu.
	out.builds = d->builder || d->params.contains("spc_silo_kind") || d->params.contains("eco_upgrade_to");
	out.armed = !d->weapons.empty();
	out.artillery = out.armed && Core::EconomyRules::Adjacency::IsArtillery(d->Param("target_classes"), d->params.contains("spc_silo_kind"));
	out.width = n("adj_w", 1.0f);
	out.depth = n("adj_d", 1.0f);
	out.size = Core::EconomyRules::Adjacency::ReadSizeClass(d->Param("adj_size").c_str());
	return out;
}
std::map<int, C::Adjacent>& Known() {               // by definition, kept for the match
	static auto& known = *new std::map<int, C::Adjacent>;   // never freed: no destructor at exit
	return known;
}
const C::Adjacent& AdjacentOf(int def) {
	auto& known = Known();
	const auto it = known.find(def);
	return it != known.end() ? it->second : known.emplace(def, ReadAdjacent(def)).first->second;
}
bool Joins(int def) { return AdjacentOf(def).Relevant(); }
Rgb LinkColour(C::LinkKind kind) {
	switch (kind) {
		case C::LinkKind::Energy: return {1.00f, 0.86f, 0.30f};   // DESIGN
		case C::LinkKind::Mass: return {0.55f, 0.85f, 1.00f};     // DESIGN
		case C::LinkKind::Reload: return {1.00f, 0.65f, 0.40f};   // DESIGN
		default: return {0.70f, 1.00f, 0.55f};                    // DESIGN
	}
}
const char* LinkText(C::LinkKind kind) {
	switch (kind) {
		case C::LinkKind::Energy: return "energy";
		case C::LinkKind::Mass: return "mass";
		case C::LinkKind::Reload: return "reload";
		default: return "upkeep";
	}
}

struct Bracket { float x0 = 0, y0 = 0, x1 = 0, y1 = 0, thick = 0; };
struct Last { int unit = -1, sets = 0; const char* mode = nullptr; std::optional<Bracket> rect; Relation relation = Relation::None; };

class UnitMarks final: public HudKit::Panel {
public:
	UnitMarks(): Panel(PanelInfo("UnitMarks", "LuaUI/Widgets/gfx_adjacency_links.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {121, {   // DESIGN: between the widgets' layers
			{"step", "", ""},
			{"action", "adjacency", "held"},
			{"callin", "DrawWorldPreUnit", "ground"},
			{"callin", "DrawWorld", "world"},
			{"callin", "DrawScreen", "screen"},
			{"callin", "UnitDamaged", "damaged"},
			{"api", "adjacencyLinks.Preview", "preview"},
			{"api", "adjacencyLinks.Show", "show"},
			{"api", "adjacencyLinks.Stats", "stats"},
			{"api", "assistTarget.Target", "target"},
			{"api", "hoverBrackets.State", "state"},
			{"api", "hoverBrackets.Sets", "sets"},
		}};
	}
	void Attach() override {
		look = ReadLook();
		Known().clear();
		cells.Clear();
		held = false;
	}
	void Update(float dt) override {
		clock += dt;
		if (held && key != 0 && !HudMarks::KeyDown(key)) held = false;
		UpdateLinks();
		UpdateAssist();
	}
	int Event(const std::string& name) override {
		if (name == "world") {
			Links();
			Assist();
			glEnable(GL_DEPTH_TEST);
		} else if (name == "ground") Brackets();
		else if (name == "screen") Combat();
		else if (name == "damaged") Damaged();
		else if (name == "held") {
			held = true;
			nextScan = 0.0f;
			key = 0;
			Call("WG.hudNative.Ask", {std::string("UnitMarks"), std::string("adjacency"), std::string("key"), std::string("adjacency")});
		} else if (name == "answer") {             // "Ctrl+j": the key itself
			const auto spec = ArgString(1);
			const auto plus = spec.rfind('+');
			const auto text = plus == std::string::npos ? spec : spec.substr(plus + 1);
			key = text.empty() ? 0 : HudMarks::KeyCode(StringToLower(text));
		} else return Query(name);
		return 0;
	}

private:
	int Query(const std::string& name) {
		if (name == "show") {                      // checks: no key to hold
			held = ArgBool(0);
			key = 0;
			nextScan = 0.0f;
			if (!held) {
				shown = false;
				links.clear();
			}
			return 0;
		}
		if (name == "preview") {                   // the links the structure being placed would make
			lua_newtable(L);
			int i = 0;
			for (const auto& l: ghostLinks) {
				const bool gives = l.from == GHOST;
				auto t = std::make_shared<HudKit::Table>();
				t->fields = {{"other", static_cast<float>(gives ? l.to : l.from)}, {"kind", std::string(LinkText(l.kind))}, {"gives", gives}};
				HudKit::PushValue(L, t);
				lua_rawseti(L, -2, ++i);           // DESIGN: the table under the row
			}
		} else if (name == "stats") {
			auto t = std::make_shared<HudKit::Table>();
			t->fields = {{"links", static_cast<float>(held ? links.size() : 0)}, {"ghost", static_cast<float>(ghostLinks.size())}, {"shown", shown}, {"structs", static_cast<float>(structs.size())}};
			HudKit::PushValue(L, t);
		} else if (name == "target") {
			if (target < 0) return 0;
			lua_pushinteger(L, target);
		} else if (name == "sets") lua_pushinteger(L, last.sets);
		else if (name == "state") return State();
		else return 0;
		return 1;
	}
	// the unit under the pointer, for the checks alone: nothing is drawn round it (playtest 1290 bug 13, owner 2026-12-31), so the
	// search through all units waits until one asks
	void PickHover() {
		last = {-1, last.sets, "hover", std::nullopt, Relation::None};
		const auto mouse = U::Mouse();
		const auto over = U::UnitNear(L, static_cast<int>(mouse.x), static_cast<int>(mouse.y));   // OR11: the pick square
		if (!over) return;
		const auto selection = M::Selection();
		const bool chosen = std::find(selection.begin(), selection.end(), *over) != selection.end();
		const auto r = HudMarks::RelationOf(L, *over);
		// any unselected unit in sight, whichever side (20-017)
		if (chosen || r != Relation::None) last = {*over, last.sets, chosen ? "selected" : "hover", std::nullopt, r};
	}
	int State() {                                  // unit, mode, rectangle, relation, thickness
		PickHover();
		if (last.unit < 0) return 0;
		lua_pushinteger(L, last.unit);
		lua_pushstring(L, last.mode);
		if (!last.rect) return 2;                  // DESIGN: results
		lua_newtable(L);
		int i = 0;
		for (const float v: {last.rect->x0, last.rect->y0, last.rect->x1, last.rect->y1}) {
			lua_pushnumber(L, v);
			lua_rawseti(L, -2, ++i);               // DESIGN: the table under the number
		}
		const auto r = last.relation;
		lua_pushstring(L, r == Relation::Own ? "own" : r == Relation::Allied ? "allied" : r == Relation::Enemy ? "enemy" : "neutral");
		lua_pushnumber(L, last.rect->thick);
		return 5;                                  // DESIGN: results
	}

	// ---- adjacency links
	std::optional<C::Structure> Ghost() {
		const auto id = U::ActiveId();
		if (!id || *id >= 0 || !Joins(-*id)) return std::nullopt;
		const auto mouse = U::Mouse();
		const auto at = U::Ground(static_cast<int>(mouse.x), static_cast<int>(mouse.y));
		if (!at) return std::nullopt;
		const int facing = HudSites::Facing();
		const auto snap = HudSites::Snap(-*id, at->x, at->z, facing);
		const auto site = HudMarks::BuildPos(-*id, snap.x, snap.y, snap.z, facing);
		const auto centre = HudSites::SiteCentre(-*id, site.x, site.z, facing);   // a naval factory stands to one side of its site
		C::Structure out{GHOST, M::MyTeam(), centre.x / MU, centre.z / MU, AdjacentOf(-*id)};
		if (facing % 2 == 1) std::swap(out.info.width, out.info.depth);   // DESIGN: turned a quarter
		return out;
	}
	void UpdateLinks() {
		const auto ghost = Ghost();
		shown = held || ghost;
		const auto& eye = camera->GetPos();
		// playtest 1290 bug 11 (owner 2026-12-31): the faint lines of normal play are off unless the option is on
		beams = !shown && ProfileIs("adjacencylinks", true) && eye.y - U::Height(eye.x, eye.z) < BEAM_HEIGHT;
		ghostLinks.clear();
		if (!shown && !beams) return;
		if (clock >= nextScan) {
			structs.clear();
			for (const auto& u: HudMarks::Units(L, Joins)) {
				if (!u.allied || !u.built) continue;
				auto info = AdjacentOf(u.def);
				const int facing = U::Facing(L, u.unit);
				if (facing % 2 != 0) std::swap(info.width, info.depth);
				const auto centre = HudSites::SiteCentre(u.def, u.x, u.z, facing);
				structs.push_back({u.unit, u.team, centre.x / MU, centre.z / MU, info});
			}
			places.clear();
			for (const auto& s: structs) places[s.id] = {s.x * MU, s.z * MU};
			links = C::Links(structs, GAP);
			if (links.size() > MAX_LINKS) links.resize(MAX_LINKS);
			nextScan = clock + (shown ? REFRESH : BEAM_REFRESH);
		}
		if (ghost) {
			places[GHOST] = {ghost->x * MU, ghost->z * MU};
			ghostLinks = C::Links(structs, GAP, &*ghost);
		}
	}
	void LinkSet(const std::vector<C::Link>& set, float alpha, float width) const {
		constexpr float POINT = 3.0f, SPEED = 0.7f, STAGGER = 0.13f;   // DESIGN: the pulses
		if (set.empty()) return;
		const auto vertex = [](float x, float z, float lift) { glVertex3f(x, U::Height(x, z) + lift, z); };
		glLineWidth(width);
		glBegin(GL_LINES);
		for (const auto& l: set) {
			const auto& a = places.at(l.from);
			const auto& b = places.at(l.to);
			const auto c = LinkColour(l.kind);
			glColor4f(c[0], c[1], c[2], alpha * C::HALF);
			vertex(a[0], a[1], LINK_LIFT);
			glColor4f(c[0], c[1], c[2], alpha);
			vertex(b[0], b[1], LINK_LIFT);
		}
		glEnd();
		const float flow = ProfileIs("reducemotion", true) ? 0.0f : clock * SPEED;
		glPointSize(width * POINT);
		glBegin(GL_POINTS);                        // pulses flowing toward the structure that benefits
		for (size_t i = 0; i < set.size(); ++i) {
			const auto& a = places.at(set[i].from);
			const auto& b = places.at(set[i].to);
			const auto c = LinkColour(set[i].kind);
			for (const float k: {0.0f, C::HALF}) {
				const float t = math::fmod(flow + k + static_cast<float>(i + 1) * STAGGER, 1.0f);
				glColor4f(c[0], c[1], c[2], alpha * math::sin(t * math::PI));
				vertex(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, LINK_LIFT + 1.0f);
			}
		}
		glEnd();
	}
	void Links() const {
		if (!shown && !beams) return;
		constexpr float ALPHA = 0.7f, WIDTH = 2.0f, GHOST_WIDTH = 3.0f;   // DESIGN
		constexpr float BEAM_ALPHA = 0.3f, BEAM_WIDTH = 1.5f;             // DESIGN: fainter in normal play
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		if (beams) {                               // PARITY (L030): depth tested, no depth write
			glEnable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			LinkSet(links, BEAM_ALPHA, BEAM_WIDTH);
			glDepthMask(GL_TRUE);
		}
		glDisable(GL_DEPTH_TEST);
		if (held) LinkSet(links, ALPHA, WIDTH);
		LinkSet(ghostLinks, 1.0f, GHOST_WIDTH);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		Leave();
	}
	static void Leave() {
		glLineWidth(1.0f);
		glPointSize(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// ---- the factory a lone selected factory assists
	void UpdateAssist() {
		constexpr int MOST = 8;                    // DESIGN: orders read
		target = C::AssistTarget(M::Selection(),
			[this](int unit) { const auto* own = U::Of(L, unit); return own != nullptr && own->factory; },
			[this](int unit) { return U::Orders(L, unit, MOST); },
			[](const auto& o) { return o.id != U::CMD_GUARD_ID || o.params.empty() ? -1 : static_cast<int>(o.params[0]); },
			[](int other) {
				const auto seen = U::Seen(other);
				const auto* def = seen.valid ? U::Find(seen.def) : nullptr;
				return def != nullptr && def->factory;
			});
	}
	void Assist() const {
		if (target < 0) return;
		const auto at = HudSites::Place(L, target);
		if (!at) return;
		const auto h = HudMarks::Half(U::Seen(target).def);
		const float y = at->y + ASSIST_LIFT;
		glColor4f(0.35f, 1.0f, 0.35f, 1.0f);       // DESIGN: the engine's selection green
		glLineWidth(2.0f);                         // DESIGN
		for (const auto& c: CORNERS) {
			const float x = at->x + c[0] * h.x, z = at->z + c[1] * h.z;
			glBegin(GL_LINE_STRIP);
			glVertex3f(x - c[0] * h.x * 2.0f * ARM, y, z);   // DESIGN
			glVertex3f(x, y, z);
			glVertex3f(x, y, z - c[1] * h.z * 2.0f * ARM);   // DESIGN
			glEnd();
		}
		Leave();
	}

	// ---- corner brackets, on the ground before the units: a unit's model covers them (UI-GAP-028 R1, R2)
	float base = 0.0f;   // the unit being bracketed: see HudMarks::ReticleFloor
	float Ground(float x, float z) const { return std::max(U::Height(x, z), base) + look.lift; }
	using Lines = std::vector<std::array<float, 3>>;   // pairs
	static void DrawLines(const Lines& lines, float thick, const Rgb& colour) {
		glColor4f(colour[0], colour[1], colour[2], 1.0f);
		glLineWidth(thick);
		glBegin(GL_LINES);
		for (const auto& v: lines) glVertex3fv(v.data());
		glEnd();
	}
	std::optional<Bracket> Set(int unit, const Rgb& colour) {
		Lines lines;
		const auto out = Shape(unit, lines, true);
		if (out) DrawLines(lines, out->thick, colour);
		return out;
	}
	// the four corners of a unit's bracket, added to lines; rect: also where they are on the screen
	std::optional<Bracket> Shape(int unit, Lines& lines, bool rect) {
		const auto at = HudMarks::BracketPlace(L, unit);
		if (!at) return std::nullopt;
		base = HudMarks::ReticleFloor(L, unit);
		const float size = HudMarks::SelectionSize(unit);
		const float h = (size > 0.0f ? look.scale * size : look.fallback * HudMarks::Radius(unit)) * C::HALF;   // R4
		const float arm = 2.0f * h * ARM;   // DESIGN
		const auto left = HudSites::OnScreen(at->x - h, Ground(at->x - h, at->z), at->z);
		const auto right = HudSites::OnScreen(at->x + h, Ground(at->x + h, at->z), at->z);
		Bracket out;
		out.thick = C::BracketWidth(right.x - left.x, right.y - left.y, HudKit::ViewSize().height, look.least, look.thickness, ARM);
		bool first = true;
		for (const auto& c: CORNERS) {
			const float x = at->x + c[0] * h, z = at->z + c[1] * h;
			const std::array<float, 3> corner{x, Ground(x, z), z};
			lines.push_back({x - c[0] * arm, Ground(x - c[0] * arm, z), z});
			lines.push_back(corner);
			lines.push_back(corner);
			lines.push_back({x, Ground(x, z - c[1] * arm), z - c[1] * arm});
			if (!rect) continue;
			const auto s = HudSites::OnScreen(x, corner[1], z);
			out.x0 = first ? s.x : std::min(out.x0, s.x);
			out.x1 = first ? s.x : std::max(out.x1, s.x);
			out.y0 = first ? s.y : std::min(out.y0, s.y);
			out.y1 = first ? s.y : std::max(out.y1, s.y);
			first = false;
		}
		return out;
	}
	void Brackets() {
		last = {};
		// over the ground whatever its slope, and into the depth buffer: the water drawn later stays under a ship's brackets
		glEnable(GL_DEPTH_TEST);
		glDepthMask(GL_TRUE);
		glDepthFunc(GL_ALWAYS);
		// DESIGN (owner 2026-12-26: "There should be one type of selection reticle only"): InputReticle marks the selected units, whoever
		// owns them (an observer's selection is never his own), so no bracket is drawn on one
		auto selection = M::Selection();
		std::sort(selection.begin(), selection.end());
		std::map<int, Lines> byWidth;             // one draw for all brackets of a width
		constexpr float STEPS = 4.0f;             // DESIGN: widths a quarter of a pixel apart
		for (const int u: U::BoxPreview()) {      // OR11: what the box being dragged would take (faf-re ui/SelectionDragger.cpp:508-531)
			if (std::binary_search(selection.begin(), selection.end(), u) || !HudMarks::OnScreen(L, u, VIEW_RADIUS)) continue;
			own.clear();
			if (const auto b = Shape(u, own, false)) {
				auto& all = byWidth[static_cast<int>(std::lround(b->thick * STEPS))];
				all.insert(all.end(), own.begin(), own.end());
			}
			++last.sets;
		}
		for (const auto& [width, lines]: byWidth) DrawLines(lines, static_cast<float>(width) / STEPS, look.selected);
		Leave();
		glDepthFunc(GL_LEQUAL);
		glDisable(GL_DEPTH_TEST);
	}

	// ---- combat cells
	void Damaged() {
		constexpr int DAMAGE = 3;                  // DESIGN: argument places (unit, def, team, damage, paralyzer)
		if (ArgNumber(DAMAGE) <= 0.0f || ArgBool(DAMAGE + 1)) return;
		if (const auto at = HudSites::Place(L, static_cast<int>(ArgNumber(0)))) cells.Hit(at->x, at->z, static_cast<float>(M::Frame()), HIT_CAP);
	}
	void Combat() {
		if (cells.Empty() || DrawPhases::Facts().ZoomLevel() < MARKER_FROM) return;
		constexpr float LEAST = 0.75f, SWING = 0.25f, RATE = 6.0f;   // DESIGN: the pulse
		constexpr int SIDES = 16;                  // DESIGN
		const float pulse = ProfileIs("reducemotion", true) ? 1.0f : LEAST + SWING * math::sin(HudKit::Now() * RATE);
		glLineWidth(2.0f);                         // DESIGN
		for (const auto& c: cells.Active(static_cast<float>(M::Frame()))) {
			const float y = U::Height(c.x, c.z);
			if (!HudMarks::InView(c.x, y, c.z, CELL)) continue;
			const auto s = HudSites::OnScreen(c.x, y, c.z);
			const float r = RING_PX * (C::HALF + C::HALF * c.heat) * pulse;
			glColor4f(1.0f, 0.35f, 0.1f, 0.35f + 0.55f * c.heat);   // DESIGN
			glBegin(GL_LINE_LOOP);
			for (int a = 0; a < SIDES; ++a) {
				const float t = static_cast<float>(a) / SIDES * 2.0f * math::PI;   // DESIGN
				glVertex3f(s.x + r * math::cos(t), s.y + r * math::sin(t), 0.0f);
			}
			glEnd();
		}
		Leave();
	}

	Look look;
	C::CombatCells cells{CELL, LIFE * M::FramesPerSecond()};
	std::vector<C::Structure> structs;
	std::vector<C::Link> links, ghostLinks;
	std::map<int, std::array<float, 2>> places;    // elmos
	bool held = false, shown = false;
	bool beams = false;                        // the faint links of normal play
	int key = 0, target = -1;  // unit zero is a valid assisted factory
	float clock = 0.0f, nextScan = 0.0f;
	Lines own;                                 // one bracket, while they are gathered
	Last last;
};

} // namespace

KT1_REGISTER_SYSTEM(UnitMarks, 8093, UnitMarks)

} // namespace KT1
