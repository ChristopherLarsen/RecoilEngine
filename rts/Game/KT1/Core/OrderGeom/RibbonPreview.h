/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the order ribbons' previews and path smoothing (D13 part 2, the port of game-build LuaUI/hud/orderline_geom.lua's
// Smooth (Douglas-Peucker then Chaikin corner cutting), PreviewPoints, EmitArrow and Chevron, and hud_orderribbons.lua's
// SetPreview (the formation drag's chevrons and facing arrow) and MovePreview's geometry (the placed order's line to the
// pointer, on its planned route, ending in an arrowhead). Engine-free: the ground height is handed in.

#ifndef KT1_CORE_ORDERGEOM_RIBBON_PREVIEW_H
#define KT1_CORE_ORDERGEOM_RIBBON_PREVIEW_H

#include <array>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonGeom.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

struct PreviewLook {
	LuaNumber smoothTol = 12;      // PLACEHOLDER (SMOOTH_TOL): path nodes a straight cut passes this close to are dropped
	int chaikin = 2;               // PLACEHOLDER (CHAIKIN): rounds of corner cutting on a planned path
	LuaNumber pathEndR = 160;      // orderline_geom PATH_END_R: a planned path counts when it ends this close to the target
	LuaNumber arrowLen = 26;       // hud_orderribbons ARROW_LEN, elmos
	int formationMax = 1024;       // PLACEHOLDER (PREVIEW_MAX): the formation preview's instances
	int moveMax = 256;             // DESIGN (MOVE_PV_MAX): the move preview's instances
	std::array<float, 4> formationColour{0.95f, 0.9f, 0.6f, 1.0f};   // PLACEHOLDER (PREVIEW_COL), alpha 1 (col[4] or 1)
};

// Simplify: the nodes a straight cut from first to last passes farther than tol from are kept (Douglas-Peucker in x, z)
inline void Simplify(const std::vector<P3>& pts, LuaNumber tol, size_t first, size_t last, std::vector<bool>& keep) {
	const LuaNumber ax = pts[first].x, az = pts[first].z, bx = pts[last].x, bz = pts[last].z;
	const LuaNumber dx = bx - ax, dz = bz - az;
	const LuaNumber len = std::sqrt(dx * dx + dz * dz);
	LuaNumber worst = -1;
	size_t wi = 0;
	bool found = false;
	for (size_t i = first + 1; i < last; ++i) {
		const LuaNumber px = pts[i].x - ax, pz = pts[i].z - az;
		const LuaNumber d = len > static_cast<LuaNumber>(1e-6) ? std::fabs(px * dz - pz * dx) / len : std::sqrt(px * px + pz * pz);
		if (d > worst) { worst = d; wi = i; found = true; }
	}
	if (found && worst > tol) {
		keep[wi] = true;
		Simplify(pts, tol, first, wi, keep);
		Simplify(pts, tol, wi, last, keep);
	}
}

// GEOM.Smooth: no stairs or kinks on a planned path; the start and the end stay where they are
inline std::vector<P3> Smooth(const std::vector<P3>& pts, const PreviewLook& pl) {
	if (pts.size() < 3) return pts;
	std::vector<bool> keep(pts.size(), false);
	keep.front() = true; keep.back() = true;
	Simplify(pts, pl.smoothTol, 0, pts.size() - 1, keep);
	std::vector<P3> cur;
	for (size_t i = 0; i < pts.size(); ++i) if (keep[i]) cur.push_back(pts[i]);
	const LuaNumber q1 = 0.75f, q2 = 0.25f;   // DESIGN: Chaikin's 1/4 and 3/4 points
	for (int round = 0; round < pl.chaikin; ++round) {
		if (cur.size() < 3) break;
		std::vector<P3> nxt{cur.front()};
		for (size_t i = 0; i + 1 < cur.size(); ++i) {
			const P3& a = cur[i];
			const P3& b = cur[i + 1];
			nxt.push_back(P3{a.x * q1 + b.x * q2, a.y * q1 + b.y * q2, a.z * q1 + b.z * q2});
			nxt.push_back(P3{a.x * q2 + b.x * q1, a.y * q2 + b.y * q1, a.z * q2 + b.z * q1});
		}
		nxt.push_back(cur.back());
		// the first and last cuts would pull the ends: the points next to them go (table.remove(nxt, 2), then #nxt - 1)
		nxt.erase(nxt.begin() + 1);
		nxt.erase(nxt.end() - 2);
		cur = std::move(nxt);
	}
	return cur;
}

// GEOM.PreviewPoints: from (fx, fz) to the pointer (tx, tz), on the planned route when it ends near the pointer, smoothed
inline std::vector<P3> PreviewPoints(LuaNumber fx, LuaNumber fz, LuaNumber tx, LuaNumber tz, const std::vector<P3>* path,
                                     const PreviewLook& pl, const Pow& pw) {
	if (path != nullptr && path->size() >= 2) {
		const P3& e = path->back();
		if (pw.Sq(e.x - tx) + pw.Sq(e.z - tz) <= pw.Sq(pl.pathEndR)) {
			std::vector<P3> pts{P3{fx, 0, fz}};
			for (size_t i = 1; i + 1 < path->size(); ++i) pts.push_back(P3{(*path)[i].x, 0, (*path)[i].z});
			pts.push_back(P3{tx, 0, tz});
			return Smooth(pts, pl);
		}
	}
	return {P3{fx, 0, fz}, P3{tx, 0, tz}};
}

// GEOM.EmitArrow: an arrowhead of length len capping a followed polyline: its base len elmos before the end, its tip the end
inline void EmitArrow(std::vector<Instance>& buf, const RibbonLook& look, const std::vector<FPt>& f, const std::array<float, 4>& col,
                      LuaNumber born, LuaNumber w, LuaNumber len, int style) {
	const FPt& e = f.back();
	const LuaNumber endU = e.u - len;
	int i = static_cast<int>(f.size()) - 2;
	while (i > 0 && f[i].u > endU) --i;
	const int si = i > 0 ? i : 0;
	const FPt& s = f[si];
	const FPt& q = (si + 1 < static_cast<int>(f.size())) ? f[si + 1] : e;
	LuaNumber t = 0;
	if (q.u > s.u) {
		const LuaNumber r = (endU - s.u) / (q.u - s.u);
		const LuaNumber lo = r > 0 ? r : 0;            // math.max(0, ...)
		t = lo < 1 ? lo : 1;                            // math.min(1, ...)
	}
	const LuaNumber bx = s.x + (q.x - s.x) * t, by = s.y + (q.y - s.y) * t, bz = s.z + (q.z - s.z) * t;
	const LuaNumber dx = e.x - bx, dz = e.z - bz;
	if (dx * dx + dz * dz < 1) return;
	Put(buf, look, bx, by, bz, 0, e.x, e.y, e.z, len, col[0], col[1], col[2], col[3], w, 2, false, false, born, 0, style);
}

// GEOM.Chevron (UI-149 v6 R6): a slot marker pointing along the drag (fx, fz), centred on (x, z), half size r: two arms
inline std::array<std::array<P3, 2>, 2> Chevron(LuaNumber x, LuaNumber z, LuaNumber fx, LuaNumber fz, LuaNumber r) {
	const LuaNumber px = -fz, pz = fx;
	const LuaNumber back = 0.7f;                         // DESIGN: the arms' back, x r behind the centre
	const P3 tip{x + fx * r, 0, z + fz * r};
	const LuaNumber bx = x - fx * r * back, bz = z - fz * r * back;
	return {{{P3{bx + px * r, 0, bz + pz * r}, tip}, {tip, P3{bx - px * r, 0, bz - pz * r}}}};
}

// hud_orderribbons SetPreview's instances: one chevron per slot ring { x, z, r } along the drag, then the facing arrow a to b
template <typename H>
std::vector<Instance> FormationPreview(const std::vector<std::array<LuaNumber, 3>>& rings, LuaNumber ax, LuaNumber az, LuaNumber bx,
                                       LuaNumber bz, LuaNumber w, H height, const RibbonLook& look, const PreviewLook& pl, const Pow& pw) {
	std::vector<Instance> buf;
	const std::array<float, 4>& col = pl.formationColour;
	const LuaNumber dx = bx - ax, dz = bz - az;
	const LuaNumber dl = std::sqrt(dx * dx + dz * dz);
	const LuaNumber minLen = 0.001f;                     // DESIGN: the Lua's facing guard
	const LuaNumber fx = dl > minLen ? dx / dl : 0, fz = dl > minLen ? dz / dl : 1;
	const LuaNumber armR = 0.6f;                         // DESIGN: a chevron's half size, x the ring
	const int room = 16;                                 // DESIGN: the Lua stops adding chevrons this close to PREVIEW_MAX
	for (const auto& r : rings) {
		for (const auto& arm : Chevron(r[0], r[1], fx, fz, r[2] * armR)) {
			LuaNumber u = 0;
			const std::vector<FPt> f = Follow({arm[0], arm[1]}, height, u, look.lift, look, pw);
			EmitRibbon(buf, look, f, col, 0, w, false, 0, false, 0);
		}
		if (static_cast<int>(buf.size()) >= pl.formationMax - room) break;
	}
	LuaNumber u = 0;
	const std::vector<FPt> f = Follow({P3{ax, 0, az}, P3{bx, 0, bz}}, height, u, look.lift, look, pw);
	const LuaNumber headW = 2.2f;                        // DESIGN: the facing arrow's head, x the line
	EmitRibbon(buf, look, f, col, 0, w, false, pl.arrowLen, false, 0);
	EmitArrow(buf, look, f, col, 0, w * headW, pl.arrowLen, 0);
	if (static_cast<int>(buf.size()) > pl.formationMax) buf.resize(static_cast<size_t>(pl.formationMax));
	return buf;
}

// hud_orderribbons MovePreview's instances: the line from (fx, fz) to the pointer (straight for an attack, else on the route),
// cut ARROW_LEN short, and its arrowhead; half width pw0 (ThinHalf of the leader's radius), the head three times as wide
template <typename H>
std::vector<Instance> MovePreview(LuaNumber fx, LuaNumber fz, LuaNumber tx, LuaNumber tz, bool straight, const std::vector<P3>* route,
                                  const std::array<float, 4>& col, bool animated, LuaNumber pw0, H height, const RibbonLook& look,
                                  const PreviewLook& pl, const Pow& pw, bool* routed = nullptr) {
	const std::vector<P3> pts = straight ? std::vector<P3>{P3{fx, 0, fz}, P3{tx, 0, tz}} : PreviewPoints(fx, fz, tx, tz, route, pl, pw);
	LuaNumber u = 0;
	const std::vector<FPt> f = Follow(pts, height, u, look.lift, look, pw);
	std::vector<Instance> buf;
	const LuaNumber headW = 3;                           // DESIGN: the arrowhead, x the line's half width
	EmitRibbon(buf, look, f, col, 0, pw0, animated, pl.arrowLen, false, 0);
	EmitArrow(buf, look, f, col, 0, pw0 * headW, pl.arrowLen, 0);
	if (static_cast<int>(buf.size()) > pl.moveMax) buf.resize(static_cast<size_t>(pl.moveMax));
	if (routed != nullptr) *routed = pts.size() > 2 && !buf.empty();
	return buf;
}

// Version 2 makes even an empty HUD selection and no placement command authoritative. Older game widgets
// sent only previewAt, so their native draw must still read the engine command and selection.
struct PreviewCommandInput {
	int version = 0, handed = 0, forced = 0;
	bool FromWidget() const { return version == 2; }

	template <typename ReadActive>
	int Command(bool useForced, ReadActive readActive) const {
		if (FromWidget()) return handed;
		return useForced ? forced : readActive();
	}
};

// GEOM.PreviewKinds with the straight ones: move, fight, patrol, attack, manual fire (20-051: an armed move shows its path too)
inline bool PreviewKind(int id) { return id == 10 || id == 16 || id == 15 || id == 20 || id == 105; }
inline bool PreviewStraight(int id) { return id == 20 || id == 105; }   // ATTACK, MANUALFIRE: never routed
inline bool Animated(int id) { return id == 15 || id == 16 || id == 39404; }   // Kinds' ANIMATED: patrol, fight, attack-move

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
