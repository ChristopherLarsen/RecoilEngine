/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Range rings (LuaUI/config/ring_palette.lua, LuaUI/lib/range_filters.lua; UI-SPEC 6.9.1, UI-GAP-017): a weapon's role, the filter
// a ring belongs to, the dashes, the ring under a point and the outline of merged rings. the colours and line
// styles. No engine include.

#ifndef KT1_CORE_INPUT_RINGS_H
#define KT1_CORE_INPUT_RINGS_H

#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/HudKit/UnitText.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace KT1::Core::Input {

// A rollover highlights only the focus army's unit. The optional all-unit
// layer still draws allied units, using their normal style.
inline bool HoverRange(int focusTeam, int team) { return focusTeam >= 0 && focusTeam == team; }
// PARITY (faf-re RangeRenderer.cpp:1550-1551 and 1615-1626, FAF multifunction.lua:46-60): my own selected or hovered unit and the
// structure being placed (focused) show their rings with the overlay off too. Only the overlay shows the other units' rings.
inline bool RingsShown(bool focused, bool overlay, bool onSelect) { return overlay || (focused && onSelect); }
// The all-unit layer leaves out a unit under construction; a selected or hovered one shows its rings all the same.
inline bool OverlayRange(bool highlighted, bool beingBuilt) { return highlighted || !beingBuilt; }
// PARITY:UI19 (rangeoverlayparams.lua:15-35): the inner military stroke is half the outer one; the selected and the hovered unit's
// strokes are as wide as any other's
inline float InnerWidth(float width) {
	constexpr float INNER = 0.5f;
	return width * INNER;
}

// Mobile factories have build commands too, but their units come from a production queue.
inline bool BuildRing(const HudKit::Def& d) {
	return d.builder && !d.Structure() && !d.factory && !d.MobileFactory() && d.options > 0;
}
// The radius of the build ring, elmos; 0: none. PARITY (blueprints-units.lua, the build range overlay): a mobile builder's
// is its build distance plus its own footprint side plus one square, the least a target adds, so the ring is where work
// can start. side: the builder's side as its real reach counts it, elmos (Core::Reach BodySide, UnitDef kt1ReachSide).
// An engineering station's is the reach its def names, measured from its centre; one that works through drones names the range
// of its help (PARITY:UI2b XEB0104_unit.bp:6 and XEB0204_unit.bp:6, StagingPlatformScanRadius, shown by rangeoverlayparams.lua:129).
// ring_misc, map units: a unit that builds nothing by itself, or whose blueprint names the radius, shows that one. PARITY:UI2b air
// pads and carriers AI.StagingPlatformScanRadius 300 (UEB5202_unit.bp:9), used if above 0, else the guard radius (faf-re, read by
// Windows: misc/RangeExtractor.cpp:182-185, 241-249); their OVERLAYMISC puts them in this profile (rangeoverlayparams.lua:129).
inline float BuildRingRadius(const HudKit::Def& d, float buildDistance, float side) {
	if (const float given = d.Number("ring_misc").value_or(0.0f); given > 0.0f) return given * HudKit::ELMOS_PER_MU;
	if (d.builder && d.Structure())
		return std::max(0.0f, d.Number("spc_station_reach").value_or(d.Number("spc_assist_range").value_or(0.0f))) * HudKit::ELMOS_PER_MU;
	return BuildRing(d) && buildDistance > 0.0f ? buildDistance + side + Reach::SQUARE : 0.0f;
}

// The radius of the shield's ring, elmos; 0: none. PARITY:UI2b (blueprints-units.lua:553-561): every unit whose blueprint has a
// shield is OVERLAYDEFENSE, and a shield structure has no weapon to give the ring (UEB4202_unit.bp:22, 51), so it is the shield's
// size. An upgrade's shield is not the blueprint's.
inline float ShieldRingRadius(const HudKit::Def& d) {
	if (d.Param("shd_kind").empty() || d.Param("shd_by_upgrade") == "1") return 0.0f;
	return std::max(0.0f, d.Number("shd_radius").value_or(0.0f)) * HudKit::ELMOS_PER_MU;
}

struct RangeWeapon {
	float range = 0, least = 0;           // elmos; least 0: no inner ring
	std::string role;
	bool interceptor = false;
	bool given = false;                   // the role is the data's range_category, not worked out here
	// Native maximum range is in elmos. The KT1 range_min parameter is in map units.
	void SetRadii(float maxElmos, float minMapUnits) {
		range = maxElmos;
		least = std::max(0.0f, minMapUnits) * HudKit::ELMOS_PER_MU;
	}
	// Only stationary selections must already be in reach. A mobile unit
	// may reposition after the click. The inner radius is centre-to-centre.
	bool AllowsCursor(bool fixed, float distance, float radius) const {
		return range > 0.0f && (!fixed || (distance >= least && distance <= range + radius));
	}
};
// PARITY:UI2b (faf-re WeaponExtractor.cpp:21-64, RangeExtractor.cpp:55-70, CountermeasureExtractor.cpp:42-50, 81-87;
// UserUnit.cpp:2848-2886, read by Windows): a unit has one ring a category: the largest range and, on its own, the smallest
// inner radius. A guessed role is not the original's category, and one ring would hide a gun's behind a missile's: guessed
// weapons keep a ring each, countermeasures excepted.
inline void AddRange(std::vector<RangeWeapon>& all, const RangeWeapon& w) {
	const auto same = std::find_if(all.begin(), all.end(), [&](const RangeWeapon& o) {
		return o.role == w.role && ((o.given && w.given) || w.role == "defence");
	});
	if (same == all.end()) return all.push_back(w);
	same->range = std::max(same->range, w.range);
	same->least = std::min(same->least, w.least);
}
inline constexpr std::array<const char*, 5> WEAPON_ROLES = {"direct", "indirect", "antiair", "antinaval", "defence"};
inline std::string WeaponRole(const std::string& targets, const std::string& arc, const std::string& artillery, bool high) {
	const auto has = [&](const char* k) { return ("," + targets + ",").find("," + std::string(k) + ",") != std::string::npos; };
	const bool ground = has("land");
	if (!ground && (has("air") || has("missile"))) return "antiair";
	if (!ground && !has("air") && (has("under water") || has("water surface") || has("sea floor"))) return "antinaval";
	return arc == "high" || artillery == "1" || high ? "indirect" : "direct";
}
// The shipped defence overlays use KT1 category tags, including on units that
// do not set the engine's native interceptor flag.
inline std::string OverlayRole(const std::string& targets, const std::string& arc, const std::string& artillery, bool high, bool interceptor) {
	if (interceptor || targets.starts_with("incoming ")) return "defence";
	return WeaponRole(targets, arc, artillery, high);
}
// The role of a weapon: the original's RangeCategory where the data gives it (customParams range_category), else the guess.
// "none", a weapon without a category, draws no ring (faf-re RUnitBlueprint.h:140; a bomber's bombs).
inline void SetRole(RangeWeapon& w, const std::string& category, const std::string& guess) {
	w.given = category == "none" || std::find(WEAPON_ROLES.begin(), WEAPON_ROLES.end(), category) != WEAPON_ROLES.end();
	w.role = w.given ? category : guess;
	w.interceptor = w.role == "defence";
}
inline std::string FilterOf(const std::string& role, bool interceptor) {
	if (interceptor) return "defence";
	return role == "stealth_radar" || role == "stealth_sonar" || role == "cloak_field" || role == "jam" ? "counter" : role;
}
inline bool Intel(const std::string& filter) { return filter == "radar" || filter == "sonar" || filter == "omni" || filter == "counter"; }
inline const char* SectionOf(const std::string& filter) { return Intel(filter) ? "intel" : "mil"; }

// the filters as one text, " antiair direct +mil -hovered ": shown filters, combined sections, conditions that are off
struct Filters {
	std::string text;                     // empty: no filters, everything shows
	bool Has(const std::string& word) const { return text.find(" " + word + " ") != std::string::npos; }
	bool Shown(const std::string& filter) const { return text.empty() || Has(filter); }
	bool Merged(const std::string& filter) const { return !text.empty() && Has(std::string("+") + SectionOf(filter)); }
	bool When(const char* condition) const { return !Has(std::string("-") + condition); }
	bool Any() const {
		if (text.empty()) return true;
		for (const char* f: {"antiair", "antinaval", "defence", "direct", "indirect", "build", "radar", "sonar", "omni", "counter"}) if (Has(f)) return true;
		return false;
	}
};

// PARITY:UI2b "combine" for the military section: one ring a unit, instead of one a category (faf-re, read by Windows:
// CombinedMilitaryExtractor.cpp:5, 32-39; RangeExtractor.cpp:65, 241-249; UserUnit.cpp:2848-2889).
// The profiles that ask a unit: the four of rangeoverlayparams.lua:52-55, always, and countermeasures and build range where
// ticked (multifunction.lua:157-172 adds every ticked filter's categories to the combined one).
// Weak secondary weapons count like any other: the WEAK* tags of blueprints-units.lua are read nowhere in faf-re, the rings read
// OVERLAY* only (render/RangeRenderer.cpp, misc/RangeExtractor.cpp, misc/CombinedMilitaryExtractor.cpp, unit/core/UserUnit.cpp).
struct CombinedReach {
	RangeWeapon every;                    // of all its weapons, with a category or not, switched off or not: the largest range and the smallest inner radius
	float build = 0;                      // elmos; the unit's build range stands for its weapons
	bool profile = false;                 // one of the four asks it though no weapon of it has the category
	bool filled = false;                  // a dummy or a death weapon: no reach, but its inner radius of 0 leaves no hole
	void Add(float maxElmos, float minMapUnits) {
		if (maxElmos <= 0.0f) return;
		RangeWeapon w;
		w.SetRadii(maxElmos, minMapUnits);
		every.least = every.range > 0.0f ? std::min(every.least, w.least) : w.least;
		every.range = std::max(every.range, w.range);
	}
};
// The unit's band in the combined ring; range 0: none. rings: its rings by category. shield: it has one, which gives no ring of
// its own here but is a countermeasure.
inline RangeWeapon CombinedRing(const Filters& f, const std::vector<RangeWeapon>& rings, const CombinedReach& reach, bool shield) {
	const bool defence = f.Has("defence");
	const bool asked = reach.profile || (defence && shield) || (f.Has("build") && reach.build > 0.0f)
		|| std::any_of(rings.begin(), rings.end(), [&](const RangeWeapon& w) { return w.role != "defence" || defence; });
	RangeWeapon out;
	if (!asked) return out;
	if (reach.build > 0.0f) out.SetRadii(reach.build, 0.0f);
	else out = reach.every;
	// INFERENCE (Windows, from faf-re UserUnit.cpp:2859-2870, Unit.cpp:13272-13280, RUnitBlueprint.cpp:953): the original reads such a
	// weapon past the end of the synced list, 0 and 0 on a one-weapon launcher (UEB2108); decided: always no hole, no reach.
	if (reach.filled) out.least = 0.0f;
	return out;
}

// What draws rings this frame. PARITY (faf-re RangeRenderer::Render; multifunction.lua, the three conditions are on when
// unset): the selected and the hovered own unit show every profile they have (weapons, build reach, intel), and the
// structure being placed its own, whether or not the military overlay is on; the overlay only adds other units.
struct RingScope {
	bool selected = false, hovered = false, preview = false;
	bool overlay = false, all = false, intelAll = false;   // with the toggle only
	bool Any() const { return selected || hovered || preview || overlay; }
};
// toggle: the military overlay; quiet: the option that hides every ring without it (HudRingsOnSelect 0)
inline RingScope ScopeOf(const Filters& f, bool toggle, bool quiet, bool intelAll) {
	const bool own = toggle || !quiet;
	return {own && f.When("selected"), own && f.When("hovered"), own && f.When("preview"),
		toggle, toggle && !f.text.empty() && f.When("all"), toggle && intelAll};
}

using Rgb = std::array<float, 3>;
struct RingLook { Rgb colour{}; float width = 1; int on = 0, period = 0; };       // period 0: solid
inline Rgb RgbOf(unsigned hex) {          // 0xRRGGBB
	constexpr unsigned BYTE = 8, MASK = 0xFF;
	return {static_cast<float>((hex >> (BYTE + BYTE)) & MASK) / MASK, static_cast<float>((hex >> BYTE) & MASK) / MASK, static_cast<float>(hex & MASK) / MASK};
}
// DESIGN (2026-11-10, UI-GAP-017 R2): one weight and dash a role, all distinct; the colours of the scheme in use and of the older one
struct RingStyle { const char* role; float width; int on, period; unsigned now, old; };
inline constexpr RingStyle RING_STYLES[] = {
	{"direct", 1.6f, 0, 0, 0xFF5145, 0xFF4738}, {"indirect", 1.0f, 4, 6, 0xFFB866, 0xFF991A}, {"antiair", 1.0f, 1, 3, 0xF04BC8, 0xCCFF26},
	{"antinaval", 1.3f, 5, 8, 0xD9772B, 0xFF59CC}, {"defence", 1.6f, 4, 6, 0xC9A86B, 0xFFE073}, {"build", 1.25f, 0, 0, 0xFFCF36, 0x40FF8C},
	{"radar", 1.3f, 0, 0, 0xFFF580, 0x26E6FF}, {"sonar", 0.7f, 4, 6, 0x2EA0E0, 0x5973FF}, {"omni", 1.6f, 1, 3, 0xBFEFF5, 0xCC73FF},
	{"stealth_radar", 0.7f, 1, 3, 0xC7A6F2, 0x9E9E9E}, {"stealth_sonar", 1.3f, 4, 6, 0x6A4FB0, 0x739EB3}, {"cloak_field", 1.6f, 5, 8, 0xE2D1FF, 0xF7F7F7},
	{"jam", 0.7f, 5, 8, 0x9A6BFF, 0xFFF24D}};
inline bool Dashed(const RingLook& look, int segment) { return look.period == 0 || segment % look.period < look.on; }   // segment from 0
inline Rgb Mixed(const Rgb& c, const Rgb& tint) {
	constexpr float MIX = 0.45f;          // DESIGN (2026-10-30)
	Rgb out;
	for (size_t i = 0; i < out.size(); ++i) out[i] = c[i] + (tint[i] - c[i]) * MIX;
	return out;
}

// PARITY:UI19 (rangeoverlayparams.lua:51-195, faf-re RangeRenderer.cpp:1206, 1288, 1566): one kind of ring in three shades, and the
// shade is the only difference: the overlay's and the placed structure's, the selection's, the hovered unit's.
enum class RingStep { Overlay, Selected, Hovered };
inline Rgb Shade(const Rgb& c, RingStep step) {
	constexpr float SELECTED = 0.19f, HOVERED = 0.27f;   // PARITY:UI19 the shares of the way to white, 2c -> 53 -> 63 and 29 -> 52 -> 63 of ff
	const float share = step == RingStep::Hovered ? HOVERED : step == RingStep::Selected ? SELECTED : 0.0f;
	Rgb out;
	for (size_t i = 0; i < out.size(); ++i) out[i] = c[i] + (1.0f - c[i]) * share;
	return out;
}

struct RangeRing {
	float x = 0, z = 0, r = 0, alpha = 0;
	std::string role, name, filter;
	float inner = 0;                      // elmos; 0: no minimum-range edge
	Rgb colour{};
	float width = 1, innerWidth = 1;      // pixels, the role's weight applied
	int layer = 0;                        // 0: drawn whole on its own; > 0: merged with the layer's other rings; < 0: a combined section's
	bool alone = false;                   // in a layer and also drawn whole (the hovered unit)
	RingStep step = RingStep::Overlay;    // its shade in its layer; the ring drawn whole on top has the hovered one
	int unit = -1;                        // whose it is; -1: the structure being placed
};
struct Arc { float x = 0, z = 0, r = 0, from = 0, to = 0; size_t source = 0; };
// the outer outline of circles: each circle's arcs outside every other circle
inline std::vector<Arc> Outline(const std::vector<const RangeRing*>& circles) {
	constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
	std::vector<Arc> out;
	for (size_t i = 0; i < circles.size(); ++i) {
		const auto& c = *circles[i];
		std::vector<std::pair<float, float>> cover;
		bool whole = false;
		for (size_t j = 0; j < circles.size(); ++j) {
			if (i == j) continue;
			const auto& o = *circles[j];
			const float dx = o.x - c.x, dz = o.z - c.z, d = std::hypot(dx, dz);
			if (d + c.r <= o.r) whole = whole || !(d == 0.0f && c.r == o.r && i < j);        // of two equal circles the first stays
			else if (d > 0.0f && d < c.r + o.r && d + o.r > c.r) {
				const float mid = std::atan2(dz, dx), half = std::acos(std::clamp((c.r * c.r + d * d - o.r * o.r) / (2.0f * c.r * d), -1.0f, 1.0f));
				const auto wrap = [](float a) { return a - TURN * std::floor(a / TURN); };
				const float a = wrap(mid - half), b = wrap(mid + half);
				if (a <= b) cover.emplace_back(a, b);
				else {
					cover.emplace_back(a, TURN);
					cover.emplace_back(0.0f, b);
				}
			}
		}
		if (whole) continue;
		std::sort(cover.begin(), cover.end());
		float at = 0.0f;
		for (const auto& [a, b]: cover) {
			if (a > at) out.push_back({c.x, c.z, c.r, at, a, i});
			at = std::max(at, b);
		}
		if (at < TURN) out.push_back({c.x, c.z, c.r, at, TURN, i});
	}
	return out;
}

// ---- merged layers (requirements/ui/RANGE-RINGS-MERGE.md, PARITY: the original's range renderer draws every selected
// unit's ring of one kind as one shape) ----
// A ring source in a layer: the band it covers, from its minimum range out to its reach (elmos).
struct RingBand { float x = 0, z = 0, inner = 0, outer = 0; };
// A visible piece of one band's edge: the outer edge, or the inner (minimum-range) edge; angles in radians, from < to.
struct RingEdge { size_t band = 0; bool inner = false; float from = 0, to = 0; };

namespace Merge {
inline constexpr float TURN = 2.0f * std::numbers::pi_v<float>;
inline constexpr float EPS = 1e-3f;      // DESIGN: elmos; closer counts as the same place or radius
using Spans = std::vector<std::pair<float, float>>;
inline float Wrap(float a) { return a - TURN * std::floor(a / TURN); }
inline void Add(Spans& s, float a, float b) {          // a..b going round, wrapped into [0, TURN)
	a = Wrap(a), b = Wrap(b);
	if (a <= b) s.emplace_back(a, b);
	else {
		s.emplace_back(a, TURN);
		s.emplace_back(0.0f, b);
	}
}
// the part of the circle (c, R) strictly inside the disk (o, r): 0 none, 1 whole, 2 the span s
inline int Inside(float cx, float cz, float R, float ox, float oz, float r, Spans& s) {
	const float dx = ox - cx, dz = oz - cz, d = std::hypot(dx, dz);
	if (d < EPS) return R < r - EPS ? 1 : 0;
	if (d + R < r - EPS) return 1;
	if (d >= R + r || d + r <= R + EPS || r <= 0.0f) return 0;
	const float mid = std::atan2(dz, dx), half = std::acos(std::clamp((R * R + d * d - r * r) / (2.0f * R * d), -1.0f, 1.0f));
	Add(s, mid - half, mid + half);
	return 2;
}
// merge sorted spans in place; true when they cover the whole turn
inline bool Join(Spans& s) {
	std::sort(s.begin(), s.end());
	Spans out;
	for (const auto& p: s) {
		if (!out.empty() && p.first <= out.back().second) out.back().second = std::max(out.back().second, p.second);
		else out.push_back(p);
	}
	s.swap(out);
	return s.size() == 1 && s[0].first <= 0.0f && s[0].second >= TURN;
}
// the part of circle (c, R) inside band b (inside its outer disk, outside its inner disk) added to cover; true: all of it
inline bool Covered(float cx, float cz, float R, const RingBand& b, Spans& cover) {
	Spans in, hole;
	const int outer = Inside(cx, cz, R, b.x, b.z, b.outer, in);
	if (outer == 0) return false;
	const int inner = b.inner > 0.0f ? Inside(cx, cz, R, b.x, b.z, b.inner, hole) : 0;
	if (inner == 1) return false;
	if (outer == 1) in = {{0.0f, TURN}};
	if (inner == 0) {
		cover.insert(cover.end(), in.begin(), in.end());
		return outer == 1;
	}
	Join(hole);                           // the span inside the hole is cut out of the span inside the band
	float at = 0.0f;
	Spans keep;
	for (const auto& h: hole) {
		if (h.first > at) keep.emplace_back(at, h.first);
		at = std::max(at, h.second);
	}
	if (at < TURN) keep.emplace_back(at, TURN);
	for (const auto& i: in)
		for (const auto& k: keep) {
			const float a = std::max(i.first, k.first), e = std::min(i.second, k.second);
			if (a < e) cover.emplace_back(a, e);
		}
	return false;
}
inline bool Same(const RingBand& a, const RingBand& b) {
	return std::abs(a.x - b.x) < EPS && std::abs(a.z - b.z) < EPS && std::abs(a.inner - b.inner) < EPS && std::abs(a.outer - b.outer) < EPS;
}
} // namespace Merge

// The outline of a layer: each band's outer and inner edges, less the parts inside another band of the layer. A unit's
// edge inside another unit's minimum-range hole stays. Of identical bands the first is kept. Neighbours are looked up
// in a grid, nearest cells first, and an edge stops as soon as it is wholly covered, so a dense blob of thousands of
// units costs a few neighbours a unit.
inline std::vector<RingEdge> LayerEdges(const std::vector<RingBand>& bands) {
	using namespace Merge;
	std::vector<RingEdge> out;
	if (bands.empty()) return out;
	float reach = 0.0f;
	for (const auto& b: bands) reach = std::max(reach, b.outer);
	constexpr float LEAST_CELL = 8.0f;    // DESIGN: elmos
	const float cell = std::max(LEAST_CELL, reach * 0.5f);
	const auto key = [](long long gx, long long gz) { return (gx << 32) ^ (gz & 0xFFFFFFFFLL); };
	std::unordered_map<long long, std::vector<size_t>> grid;
	const auto cellOf = [&](float v) { return static_cast<long long>(std::floor(v / cell)); };
	for (size_t i = 0; i < bands.size(); ++i) grid[key(cellOf(bands[i].x), cellOf(bands[i].z))].push_back(i);
	std::vector<size_t> order(bands.size());   // identical bands sort next to each other; all but the first are twins
	for (size_t i = 0; i < order.size(); ++i) order[i] = i;
	const auto less = [&](size_t a, size_t b) {
		const auto& p = bands[a];
		const auto& q = bands[b];
		return std::tie(p.x, p.z, p.inner, p.outer, a) < std::tie(q.x, q.z, q.inner, q.outer, b);
	};
	std::sort(order.begin(), order.end(), less);
	std::vector<char> twin(bands.size(), 0);
	for (size_t k = 1, first = order[0]; k < order.size(); ++k) {
		if (Same(bands[order[k]], bands[first])) {
			const size_t keep = std::min(first, order[k]);
			twin[keep == first ? order[k] : first] = 1;
			first = keep;
		} else first = order[k];
	}
	constexpr int CHECK_EVERY = 8;        // DESIGN: covers added between whole-turn checks
	Spans cover;
	for (size_t i = 0; i < bands.size(); ++i) {
		const auto& c = bands[i];
		if (c.outer <= 0.0f || twin[i]) continue;
		const long long gx = cellOf(c.x), gz = cellOf(c.z);
		for (const bool inner: {false, true}) {
			const float R = inner ? c.inner : c.outer;
			if (R <= 0.0f) continue;
			cover.clear();
			bool whole = false;
			int added = 0;
			const long long rings = static_cast<long long>(std::ceil((R + reach) / cell)) + 1;
			for (long long k = 0; k <= rings && !whole; ++k) {
				for (long long x = gx - k; x <= gx + k && !whole; ++x)
					for (long long z = gz - k; z <= gz + k && !whole; ++z) {
						if (std::max(std::abs(x - gx), std::abs(z - gz)) != k) continue;   // this ring of cells only
						const auto found = grid.find(key(x, z));
						if (found == grid.end()) continue;
						for (size_t j: found->second) {
							if (j == i || Same(bands[j], c)) continue;
							const size_t before = cover.size();
							if (Covered(c.x, c.z, R, bands[j], cover)) { whole = true; break; }
							if (cover.size() > before && ++added % CHECK_EVERY == 0 && Join(cover)) { whole = true; break; }
						}
					}
				if (!whole) whole = Join(cover);
			}
			if (whole) continue;
			Join(cover);
			float at = 0.0f;
			for (const auto& [a, b]: cover) {
				if (a > at) out.push_back({i, inner, at, a});
				at = std::max(at, b);
			}
			if (at < TURN) out.push_back({i, inner, at, TURN});
		}
	}
	return out;
}

// The cursor preview and the hovered unit submit both circles, even over a merged selection.
inline void WholeRingEdges(std::vector<RingEdge>& edges, size_t i, const RangeRing& ring) {
	edges.push_back({i, false, 0.0f, Merge::TURN});
	if (ring.inner > 0.0f) edges.push_back({i, true, 0.0f, Merge::TURN});
}

// Hit only arcs submitted for this frame. Here band indexes the original ring list.
// The closest point on a clipped arc can be a join even when the radial projection is hidden.
inline const RangeRing* RingAt(const std::vector<RangeRing>& rings, const std::vector<RingEdge>& edges, float x, float z) {
	constexpr float NEAR = 14.0f;   // DESIGN: elmos
	float least = NEAR;
	size_t best = rings.size();
	for (const auto& e: edges) {
		if (e.band >= rings.size()) continue;
		const auto& g = rings[e.band];
		const float dx = x - g.x, dz = z - g.z, radius = e.inner ? g.inner : g.r;
		float d = std::abs(std::hypot(dx, dz) - radius);
		if (!(d <= least)) continue;
		if (e.from > 0.0f || e.to < Merge::TURN) {
			const float angle = Merge::Wrap(std::atan2(dz, dx));
			if (angle < e.from || angle > e.to) {
				const auto endDistance = [&](float a) {
					if (a == Merge::TURN) a = 0.0f;   // keep the two sides of the seam identical at the tolerance
					return std::hypot(dx - radius * std::cos(a), dz - radius * std::sin(a));
				};
				d = std::min(endDistance(e.from), endDistance(e.to));
			}
		}
		// Preserve the old last-ring tie break, independent of layer draw order.
		if (d > least || (d == least && best != rings.size() && e.band < best)) continue;
		least = d;
		best = e.band;
	}
	return best == rings.size() ? nullptr : &rings[best];
}

} // namespace KT1::Core::Input

#endif
