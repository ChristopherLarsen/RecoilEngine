/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Structure placement and queued build sites: sizes, rows, reasons, builder reach, start times and the outline path
// (code/LuaUI/Widgets/hud_placement.lua, hud_buildsites.lua, LuaUI/lib/site_ghost.lua, build_grid.lua). No engine include.

#ifndef KT1_CORE_HUD_PLACEMENT_PLACE_H
#define KT1_CORE_HUD_PLACEMENT_PLACE_H

#include "Game/KT1/Core/HudKit/UnitText.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace KT1::Core::HudPlacement {

constexpr float SQUARE = 8.0f;            // REQ OUT-0001: elmos a footprint square
constexpr int MAX_SITES = 60;             // PLACEHOLDER (UI-GAP-003)
constexpr float SPACING_STEP = 16.0f;     // DESIGN: elmos a step of the build spacing
constexpr float PATH_STEP = 8.0f;         // PARITY c BVI-04
constexpr int EAST = 1, WEST = 3;         // DESIGN: the facings that swap the sides

struct Size { float w = 0, h = 0; };
inline Size Turn(Size s, int facing) { return facing == EAST || facing == WEST ? Size{s.h, s.w} : s; }
inline Size Footprint(int xsize, int zsize, int facing) {
	return Turn({static_cast<float>(xsize) * SQUARE, static_cast<float>(zsize) * SQUARE}, facing);
}
// the size two customParams give, else the footprint
inline Size Sized(const HudKit::Def& def, const char* x, const char* z, int xsize, int zsize, int facing) {
	const auto w = def.Number(x);
	if (!w) return Footprint(xsize, zsize, facing);
	return Turn({*w, def.Number(z).value_or(*w)}, facing);
}
inline Size Place(const HudKit::Def& d, int xs, int zs, int facing) { return Sized(d, "place_x", "place_z", xs, zs, facing); }   // BLD-006 v2 R5
// Structures without a separate visual skirt still reserve their full placement rectangle.
inline Size Skirt(const HudKit::Def& d, int xs, int zs, int facing) {
	return d.Number("skirt_x") ? Sized(d, "skirt_x", "skirt_z", xs, zs, facing) : Place(d, xs, zs, facing);
}

// REQ UI-GAP-003 v7 R1, R10: the row step; a kind with no skirt keeps its placement rectangle
inline Size Pitch(const HudKit::Def& d, int xs, int zs, int facing, float gap) {
	const auto f = Footprint(xs, zs, facing);
	const auto p = Skirt(d, xs, zs, facing);
	return {std::max(f.w, p.w) + gap, std::max(f.h, p.h) + gap};
}
// BP1c: the whole steps in the drag, plus one (faf-re moho/ui/UiRuntimeTypes.cpp:8547-8554)
inline int SiteCount(float d, float pitch) {
	return static_cast<int>(std::floor(std::fabs(d) / pitch)) + 1;
}

struct Point { float x = 0, z = 0; };
// 17-023, BP1c: only kinds marked DRAGBUILD follow a drag, any other stays one site (faf-re UiRuntimeTypes.cpp:8018-8034). Of what
// our engineers build the original leaves out hydrocarbon plants, radar, sonar, omni, stealth generators and both optics
// (units.nx2: UEB1102, UEB3101, UEB3102, UEB3104, UEB4203, XAB3301, XRB3301 and their kin)
inline bool RowAllowed(const HudKit::Def& d) {
	const auto code = d.Param("eco_code");
	for (const char* word: {"-HYDRO-", "-RADAR-", "-SONAR-", "-OMNI-", "-COUNTER-", "-OPTICS-"})
		if (code.find(word) != std::string::npos) return false;
	return true;
}
inline Point TurnOffset(Point p, int turns) {
	for (int t = 0; t < (turns & 3); ++t) p = {p.z, -p.x};
	return p;
}
// the raw places of a gesture from press a to b: with rect the box, else a line that keeps the drag's slant: one step of the
// building's longer side along the longer axis, the other axis in proportion (faf-re UiRuntimeTypes.cpp:8518-8555, 8736-8781).
// first is the snapped a; the shorter axis counts from a itself, each place is snapped on its own
inline std::vector<Point> Layout(Point first, Point a, Point b, bool rect, Size pitch, bool allowRow = true) {
	if (!allowRow) return {first};
	const float dx = b.x - a.x, dz = b.z - a.z;
	const float sx = dx < 0.0f ? -1.0f : 1.0f, sz = dz < 0.0f ? -1.0f : 1.0f;
	std::vector<Point> out;
	if (!rect) {
		const float step = std::max(pitch.w, pitch.h);
		const bool wide = std::fabs(dx) >= std::fabs(dz);
		const float along = wide ? dx : dz, slant = along == 0.0f ? 0.0f : (wide ? dz : dx) / std::fabs(along) * step;
		const int n = std::min(SiteCount(along, step), MAX_SITES);
		out.push_back(first);
		for (int i = 1; i < n; ++i) {
			const float t = static_cast<float>(i);
			out.push_back(wide ? Point{first.x + sx * t * step, a.z + t * slant} : Point{a.x + t * slant, first.z + sz * t * step});
		}
		return out;
	}
	const int nx = SiteCount(dx, pitch.w), nz = SiteCount(dz, pitch.h);
	for (int j = 0; j < nz && out.size() < MAX_SITES; ++j)
		for (int i = 0; i < nx && out.size() < MAX_SITES; ++i)
			out.push_back({first.x + sx * static_cast<float>(i) * pitch.w, first.z + sz * static_cast<float>(j) * pitch.h});
	return out;
}

struct Builder { float x = 0, z = 0, r = 0; bool mobile = true; };
// a footprint within a builder's reach; with no builder there is nothing to say
inline bool InReach(Point c, Size s, const std::vector<Builder>& builders) {
	constexpr float HALF = 0.5f;          // DESIGN: halves
	if (builders.empty()) return true;
	return std::any_of(builders.begin(), builders.end(), [&](const Builder& b) {
		const float dx = std::max(std::fabs(b.x - c.x) - s.w * HALF, 0.0f), dz = std::max(std::fabs(b.z - c.z) - s.h * HALF, 0.0f);
		return dx * dx + dz * dz <= b.r * b.r;
	});
}

// what a site's check found (BLD-004 v3 R6: one reason, in this order)
struct Found {
	bool listed = true, outside = false, blocked = false, structure = false, foe = false, unit = false, prop = false;
	bool wet = false, water = false, needsPoint = false, deposit = true;
	std::string ground = {};   // the placement rule's own refusal of the ground (Placement::GroundRefusal); empty: none
};
struct Verdict { std::string reason, note; };   // empty: none
inline void CheckReach(Verdict& verdict, Point point, Size size, const std::vector<Builder>& builders) {
	if (!verdict.reason.empty() || InReach(point, size, builders)) return;
	if (std::none_of(builders.begin(), builders.end(), [](const Builder& b) { return b.mobile; }))
		verdict.reason = "out of build range";
	else if (verdict.note.empty()) verdict.note = "builder must move";
}

inline bool NearbySkirt(Point site, Size size, Point other, Size skirt) {
	return std::fabs(site.x - other.x) <= (size.w + skirt.w) * 0.5f + SQUARE
		&& std::fabs(site.z - other.z) <= (size.h + skirt.h) * 0.5f + SQUARE;
}

inline Verdict Judge(const Found& f) {
	if (!f.listed) return {"not in build list", {}};
	if (f.outside) return {"outside map", {}};
	if (!f.ground.empty()) return {f.ground, {}};                      // BLD-004 R6: the ground before a structure in the way
	if (f.blocked && !f.structure && !f.prop) return {f.wet && !f.water ? "wrong terrain" : "too steep", {}};
	if (f.structure) return {"overlaps structure", {}};
	if (f.foe) return {"blocked by unit", {}};                         // UI-GAP-006 v3 R8, case A
	if (f.needsPoint && !f.deposit) return {"no deposit", {}};         // BLD-001 v12 R7
	return {{}, f.unit ? "unit in the way" : f.prop ? "cleared on start" : ""};
}

// when each queued site of one builder starts, seconds from now
struct Work { float x = 0, z = 0, work = 0; };
inline std::vector<float> StartTimes(float ux, float uz, float speed, float power, const std::vector<Work>& list) {
	std::vector<float> out;
	float t = 0.0f;
	for (const auto& s: list) {
		const float dx = s.x - ux, dz = s.z - uz;
		if (speed > 0.0f) t += std::sqrt(dx * dx + dz * dz) / speed;
		out.push_back(t);
		if (power > 0.0f) t += s.work / power;
		ux = s.x;
		uz = s.z;
	}
	return out;
}
inline std::string StartLabel(float t) {  // "0:12"; under half a second "now"
	constexpr int MINUTE = 60;            // DESIGN: seconds
	if (t < 0.5f) return "now";           // DESIGN
	const int s = static_cast<int>(std::floor(t + 0.5f));   // DESIGN: to the nearest
	const auto two = std::to_string(s % MINUTE);
	return std::to_string(s / MINUTE) + ":" + (two.size() < 2 ? "0" : "") + two;   // DESIGN: two digits
}

// the outline round a rectangle, `step` elmos between points so it follows the terrain
inline std::vector<Point> Path(float x, float z, Size s, float step = PATH_STEP) {
	constexpr float HALF = 0.5f;          // DESIGN: halves
	const float x0 = x - s.w * HALF, z0 = z - s.h * HALF, x1 = x + s.w * HALF, z1 = z + s.h * HALF;
	const Point corners[] = {{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}, {x0, z0}};
	std::vector<Point> out;
	for (size_t e = 0; e + 1 < std::size(corners); ++e) {
		const auto a = corners[e], b = corners[e + 1];
		const int n = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(b.x - a.x), std::fabs(b.z - a.z)) / step)));
		for (int i = 0; i < n; ++i) {
			const float t = static_cast<float>(i) / static_cast<float>(n);
			out.push_back({a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t});
		}
	}
	return out;
}

enum class Look { VALID, BLOCKED, EXISTING, ELIGIBLE, QUEUED };
struct Colour { float r, g, b, a; };
// the outline's (BLD-010 R4)
inline Colour OutlineColour(Look s) {
	constexpr float G = 216.0f / 255.0f, Q = 128.0f / 255.0f;   // PARITY c BVI-01
	constexpr float A = 0.847f, QA = 0.75f;                     // PARITY c BVI-01
	switch (s) {
		case Look::BLOCKED: return {G, 0, 0, A};
		case Look::ELIGIBLE: return {0, 1, 0, 1};
		case Look::QUEUED: return {0, Q, 1, QA};
		default: return {0, G, 0, A};
	}
}

} // namespace KT1::Core::HudPlacement

#endif
