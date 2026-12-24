/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: order ribbon geometry (D13, the port of game-build LuaUI/hud/orderline_geom.lua's parts the ribbon look uses:
// Follow, Put, EmitRibbon, EmitNode, ConnectorPoints, OrdStop, the fan lanes, PatrolClosing, FootprintSides, AirFirstLeg,
// the sizes, the kinds' marker shapes and decals, ExcludedTarget, LegsPerUnit). Engine-free.
// Instances are NF = 24 floats: p0 (x, y, z, u0), p1 (x, y, z, u1), colour (r, g, b, a), par (width, kind, anim, follow),
// ext (born = the leg index, shape, style, key), inst (4 slots the engine fills with the unit's data). Arithmetic in the Lua's
// float, in its order; the Lua's `^` is the engine's math::pow, handed in (Pow), as trig is elsewhere.

#ifndef KT1_CORE_ORDERGEOM_RIBBON_GEOM_H
#define KT1_CORE_ORDERGEOM_RIBBON_GEOM_H

#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/DetMath.h"
#include "Game/KT1/Core/OrderGeom/ClassicLines.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

using DetMath::LuaNumber;

// the engine's math::pow, as the Lua's `a ^ b` (luaconf.h luai_numpow)
struct Pow {
	LuaNumber (*pow)(LuaNumber a, LuaNumber b);
	LuaNumber Sq(LuaNumber a) const { return pow(a, 2); }
};

// orderline_geom G and hud_orderribbons' numbers
struct RibbonLook {
	LuaNumber step = 24;            // PLACEHOLDER (STEP): elmos between ground samples
	LuaNumber lift = 5;             // PLACEHOLDER (LIFT): elmos above the ground
	LuaNumber tol = 1.5f;           // PLACEHOLDER (TOL): elmos a straight piece may leave the sampled ground
	int maxInst = 16384;            // MAX_INST
	LuaNumber growMax = 10;         // DESIGN (GROW_MAX)
	LuaNumber thin = 0.2f;          // DESIGN (THIN)
	LuaNumber thinMin = 0.8f;       // DESIGN (THIN_MIN)
	LuaNumber fanR = 16;            // DESIGN (FAN_R)
	LuaNumber fanGap = 2.4f;        // DESIGN (FAN_GAP)
	LuaNumber stopR = 12;           // DESIGN (STOP_R)
	LuaNumber airFirstW = 0.6f;     // DESIGN (AIR_FIRST_W)
	int legBudget = 4000;           // DESIGN (LEG_BUDGET)
	LuaNumber markW = 5 * 1.7f;     // hud_orderribbons WIDTH (PLACEHOLDER) x MARK_W (DESIGN): a waypoint marker's half size
	LuaNumber airMax = 320;         // DESIGN (AIR_MAX): aircraft lines at most this high
	LuaNumber airDefault = 150;     // the Lua's `def.cruiseAltitude or def.wantedHeight or 150`
	LuaNumber rallyMarkW = 18;      // the factory rally marker's half size (Emit's Marker(..., 18, 1)), DESIGN
	LuaNumber footW = 0.7f;         // a build site's footprint outline, x the line's half width, DESIGN
	LuaNumber headingMin = 1e-3f;   // the marker's heading is normalised above this length (Emit)
	int maxCmds = 24;               // PLACEHOLDER (MAX_CMDS): queued orders drawn per unit
	int minCmds = 2;                // LegsPerUnit's least
};

constexpr int NF = 24;              // floats per instance (orderline_geom NF)
constexpr int SHAPE_DOT = 2;        // hud_orderribbons SHAPE_DOT, orderline_geom NODE_SHAPE and SHAPE_DEFAULT (a dot), DESIGN
constexpr int SHAPE_BUILD = 105;    // Kinds' SHAPE_BUILD: mobile build shares the repair marker (UI-153 v5 R2)
constexpr int SHAPE_MOVE_LINE = 100;   // a move leg's ribbon pieces carry it in ext.y: the shader draws them with the move line's look (UI-153 v10 R18)
constexpr int CMD_MOVE = 10;       // DESIGN: the engine's CMD.MOVE

// GEOM.GroupScale, LineHalf, ThinHalf (UI-151, path-lines-4 item 2)
inline LuaNumber GroupScale(int n, const RibbonLook& look) {
	if (n <= 1) return 1;
	const LuaNumber s = std::sqrt(static_cast<LuaNumber>(n));
	return (s < look.growMax) ? s : look.growMax;        // math.min(GROW_MAX, sqrt(n))
}
inline LuaNumber LineHalf(LuaNumber base, int n, const RibbonLook& look) { return base * GroupScale(n, look); }
inline LuaNumber ThinHalf(LuaNumber radius, const RibbonLook& look) {
	const LuaNumber t = look.thin * radius;
	return (t > look.thinMin) ? t : look.thinMin;         // math.max(THIN_MIN, THIN * radius)
}

// GEOM.LegsPerUnit (item 11): the legs budget over the shown units
inline int LegsPerUnit(int nUnits, const RibbonLook& look) {
	if (nUnits <= 0) return look.maxCmds;
	const int per = static_cast<int>(std::floor(static_cast<LuaNumber>(look.legBudget) / static_cast<LuaNumber>(nUnits)));
	const int m = per < look.maxCmds ? per : look.maxCmds;
	return m > look.minCmds ? m : look.minCmds;
}

// Kinds' SHAPE (UI-153 v5 R2): the order's own marker; others the default dot
inline int ShapeOf(int id) {
	if (id < 0) return SHAPE_BUILD;
	switch (id) {
		case 10: return 100;                                     // MOVE
		case 16: case 39404: return 101;                         // FIGHT, attack-move
		case 20: case 21: case 105: case 39510: return 102;      // ATTACK, AREA_ATTACK, MANUALFIRE, tactical
		case 15: return 103;                                     // PATROL
		case 25: case 39415: return 104;                         // GUARD, of a unit or a spot
		case 40: case 110: case 125: case 39500: return 105;     // REPAIR, RESTORE, RESURRECT, dock
		case 90: return 106;                                     // RECLAIM
		case 130: return 107;                                    // CAPTURE
		case 39511: return 108;                                  // strategic launch
		case 39520: return 109;                                  // sacrifice
		case 75: case 76: return 110;                            // LOAD_UNITS, LOAD_ONTO
		case 80: case 81: return 111;                            // UNLOAD_UNITS, UNLOAD_UNIT
		case 39402: return 112;                                  // ferry
		case 39260: return 113;                                  // teleport
		default: return SHAPE_DOT;
	}
}
// hud_orderribbons DECAL (ORDER-DECALS.md): move, patrol, attack-move and ferry draw their decal; every other marker a dot
inline int MarkerShape(int shape) {
	switch (shape) {
		case 100: return 120;
		case 103: return 121;
		case 101: return 122;
		case 112: return 123;
		default: return SHAPE_DOT;
	}
}
// hud_orderribbons PATHED: the orders whose first leg may end at a stop point
inline bool Pathed(int id) { return id == 10 || id == 16 || id == 15 || id == 39404; }

// orderline_geom PALETTE with the 4th value (a transport line is 0.67 at normal: audit gap D)
inline std::array<float, 4> RibbonColour(Fam f, bool oldHues) {
	const std::array<float, 3>& c = oldHues ? PaletteOld(f) : PaletteNew(f);
	const float a = (f == Fam::Logistics) ? 0.67f : 1.0f;   // DESIGN (PALETTE logistics' 4th)
	return {c[0], c[1], c[2], a};
}

// orderline_geom PALETTE ferry (DESIGN): new the logistics colour, old its own; 0.67 at normal (audit gap D)
inline std::array<float, 4> FerryColour(bool oldHues) {
	return oldHues ? std::array<float, 4>{1.0f, 0.95f, 0.62f, 0.67f} : std::array<float, 4>{101.0f / 255.0f, 75.0f / 255.0f, 194.0f / 255.0f, 0.67f};
}

// one instance
using Instance = std::array<float, NF>;

// GEOM.Put: false past maxInst (the Lua returns n unchanged)
inline bool Put(std::vector<Instance>& buf, const RibbonLook& look, LuaNumber x0, LuaNumber y0, LuaNumber z0, LuaNumber u0, LuaNumber x1,
                LuaNumber y1, LuaNumber z1, LuaNumber u1, LuaNumber r, LuaNumber g, LuaNumber b, LuaNumber a, LuaNumber w, int kind,
                bool anim, bool follow, LuaNumber born, int shape, int style) {
	if (static_cast<int>(buf.size()) >= look.maxInst) return false;
	buf.push_back(Instance{x0, y0, z0, u0, x1, y1, z1, u1, r, g, b, a, w, static_cast<float>(kind), anim ? 1.0f : 0.0f,
	                       follow ? 1.0f : 0.0f, born, static_cast<float>(shape), static_cast<float>(style), 0, 0, 0, 0, 0});
	return true;
}

struct P3 { LuaNumber x = 0, y = 0, z = 0; };
struct FPt { LuaNumber x = 0, y = 0, z = 0, u = 0; };   // a followed point: u = elmos along the line

// GEOM.Follow: the polyline resampled every STEP on the ground (water level at least), lift above it; then the samples a straight
// piece covers within TOL dropped (one pass of slope windows). u runs on from its value and is left at the end.
template <typename H>
std::vector<FPt> Follow(const std::vector<P3>& pts, H height, LuaNumber& u, LuaNumber lift, const RibbonLook& look, const Pow& pw) {
	std::vector<FPt> raw;
	std::vector<bool> corner;
	auto put = [&](LuaNumber x, LuaNumber z) {
		const LuaNumber h = height(x, z);
		raw.push_back(FPt{x, ((h > 0) ? h : 0) + lift, z, u});   // math.max(Height(x, z), 0) + lift
		corner.push_back(false);
	};
	put(pts[0].x, pts[0].z);
	corner[0] = true;
	for (size_t i = 1; i < pts.size(); ++i) {
		const LuaNumber ax = pts[i - 1].x, az = pts[i - 1].z, bx = pts[i].x, bz = pts[i].z;
		const LuaNumber len = std::sqrt(pw.Sq(bx - ax) + pw.Sq(bz - az));
		const LuaNumber c = std::ceil(len / look.step);
		const int n = c > 1 ? static_cast<int>(c) : 1;
		const LuaNumber fn = static_cast<LuaNumber>(n);
		for (int k = 1; k <= n; ++k) {
			const LuaNumber t = static_cast<LuaNumber>(k) / fn;
			u = u + len / fn;
			put(ax + (bx - ax) * t, az + (bz - az) * t);
		}
		corner.back() = true;
	}
	std::vector<FPt> out{raw[0]};
	FPt A = raw[0];
	const LuaNumber inf = std::numeric_limits<LuaNumber>::infinity();
	LuaNumber lo = -inf, hi = inf;
	auto window = [&](const FPt& p, LuaNumber& l, LuaNumber& h, LuaNumber& sl) {
		const LuaNumber d = p.u - A.u;
		const LuaNumber du = (static_cast<LuaNumber>(1e-6) > d) ? static_cast<LuaNumber>(1e-6) : d;   // math.max(p[4] - A[4], 1e-6)
		l = (p.y - look.tol - A.y) / du;
		h = (p.y + look.tol - A.y) / du;
		sl = (p.y - A.y) / du;
	};
	for (size_t i = 1; i < raw.size(); ++i) {
		const FPt& p = raw[i];
		LuaNumber l = 0, h = 0, sl = 0;
		window(p, l, h, sl);
		if (sl < lo || sl > hi) {
			A = raw[i - 1];
			out.push_back(A);
			window(p, l, h, sl);
			lo = l; hi = h;
		} else {
			lo = (l > lo) ? l : lo;   // math.max(lo, l)
			hi = (h < hi) ? h : hi;   // math.min(hi, h)
		}
		if (corner[i]) {
			out.push_back(p);
			A = p; lo = -inf; hi = inf;
		}
	}
	return out;
}

// GEOM.EmitRibbon: a followed polyline as ribbon pieces (kind 0), cut `stop` elmos short of its end
inline void EmitRibbon(std::vector<Instance>& buf, const RibbonLook& look, const std::vector<FPt>& f, const std::array<float, 4>& col,
                       LuaNumber born, LuaNumber w, bool anim, LuaNumber stop, bool follow, int style) {
	const LuaNumber endU = f.back().u - stop;
	for (size_t i = 1; i < f.size(); ++i) {
		const FPt& p = f[i - 1];
		FPt q = f[i];
		if (p.u >= endU) break;
		if (q.u > endU) {
			const LuaNumber t = (endU - p.u) / (q.u - p.u);
			q = FPt{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t, endU};
		}
		Put(buf, look, p.x, p.y, p.z, p.u, q.x, q.y, q.z, q.u, col[0], col[1], col[2], col[3], w, 0, anim, follow, born, 0, style);
	}
}

// GEOM.EmitNode: the queue-head dot (ext.x = -1: it lights with any hovered part of its chain); follow: it rides its unit
inline void EmitNode(std::vector<Instance>& buf, const RibbonLook& look, LuaNumber x, LuaNumber y, LuaNumber z, const std::array<float, 4>& col,
                     LuaNumber mw, bool follow) {
	Put(buf, look, x, y, z, 0, x, y, z, 0, col[0], col[1], col[2], 1, mw, 1, false, follow, -1, SHAPE_DOT, 0);
}

// GEOM.OrdStop (PTH-003 R1): the published stop point when it belongs to the leg (within STOP_R of its target)
inline bool OrdStop(LuaNumber legX, LuaNumber legZ, LuaNumber x, LuaNumber z, const RibbonLook& look, const Pow& pw) {
	return !(pw.Sq(x - legX) + pw.Sq(z - legZ) > pw.Sq(look.stopR));
}

// GEOM.FanCell: a waypoint's cell (FAN_R)
using FanCell = std::pair<LuaNumber, LuaNumber>;
inline FanCell FanCellOf(LuaNumber x, LuaNumber z, const RibbonLook& look) {
	return {std::floor(x / look.fanR + DetMath::HALF), std::floor(z / look.fanR + DetMath::HALF)};
}
using FanUsers = std::map<FanCell, std::set<int>>;   // cell -> group ids there

// GEOM.FanLane: the lane of group gid at a cell, in lane units (0 when alone)
inline LuaNumber FanLane(const FanUsers& users, const FanCell& cell, int gid) {
	const auto it = users.find(cell);
	if (it == users.end() || it->second.size() < 2) return 0;
	const LuaNumber n = static_cast<LuaNumber>(it->second.size());
	LuaNumber i = 1;
	for (const int k : it->second) {                     // table.sort(ids): ascending
		if (k == gid) return i - 1 - (n - 1) / 2;
		i = i + 1;
	}
	return 0;
}

// GEOM.FanOffset: a polyline shifted across itself, off0 at its start to off1 at its end, linear by length
inline std::vector<P3> FanOffset(const std::vector<P3>& pts, LuaNumber off0, LuaNumber off1, const Pow& pw) {
	if ((off0 == 0 && off1 == 0) || pts.size() < 2) return pts;
	LuaNumber total = 0;
	std::vector<LuaNumber> acc{0};
	for (size_t i = 1; i < pts.size(); ++i) {
		total = total + std::sqrt(pw.Sq(pts[i].x - pts[i - 1].x) + pw.Sq(pts[i].z - pts[i - 1].z));
		acc.push_back(total);
	}
	std::vector<P3> out;
	const size_t m = pts.size();
	for (size_t i = 0; i < m; ++i) {
		const P3& a = pts[i > 0 ? i - 1 : 0];
		const P3& b = pts[i + 1 < m ? i + 1 : m - 1];
		const LuaNumber dx = b.x - a.x, dz = b.z - a.z;
		const LuaNumber d = std::sqrt(dx * dx + dz * dz);
		const LuaNumber t = total > 0 ? acc[i] / total : 0;
		const LuaNumber off = off0 + (off1 - off0) * t;
		if (d > static_cast<LuaNumber>(1e-6)) out.push_back(P3{pts[i].x - dz / d * off, pts[i].y, pts[i].z + dx / d * off});
		else out.push_back(pts[i]);
	}
	return out;
}

// GEOM.AirFirstLeg (UI-153 v6 R11): the first leg rises straight from the aircraft (air elmos above the ground) to its waypoint
inline std::vector<FPt> AirFirstLeg(const std::vector<FPt>& f, LuaNumber air, const RibbonLook& look) {
	if (f.size() < 2) return f;
	const FPt& a = f.front();
	return {FPt{a.x, a.y - look.lift + air, a.z, a.u}, f.back()};
}

// GEOM.FootprintSides (UI-153 v6 R13): the four sides of a build site's footprint
inline std::array<std::array<P3, 2>, 4> FootprintSides(LuaNumber x, LuaNumber z, LuaNumber hx, LuaNumber hz) {
	const P3 a{x - hx, 0, z - hz}, b{x + hx, 0, z - hz}, c{x + hx, 0, z + hz}, d{x - hx, 0, z + hz};
	return {{{a, b}, {b, c}, {c, d}, {d, a}}};
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
