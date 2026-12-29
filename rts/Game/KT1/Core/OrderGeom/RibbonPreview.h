/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the move preview's geometry (the line drawn while a destination is chosen with the queue key held and the
// "arrow line" option on). PARITY-VALUES. Reference read: faf-re sim/CWldSession.cpp (DrawPathPreview), ui/CUIWorldView.cpp
// (PickPathPreviewSubject, SimplifyPathSpan, RenderCommandGraph). Engine-free: the ground height is handed in.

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
	LuaNumber smoothTol = 12;      // PLACEHOLDER (SMOOTH_TOL): a queued path leg's simplify tolerance
	int chaikin = 2;               // PLACEHOLDER (CHAIKIN): rounds of corner cutting on a queued path leg
	LuaNumber pathEndR = 160;      // orderline_geom PATH_END_R: a queued path leg counts when it ends this close to its goal
	LuaNumber smoothness = 16;     // PARITY:ui_PathSmoothness 2 map units x 8 elmos: the move preview's tolerance and tangent limit
	int curveSteps = 8;            // DESIGN: the move preview's samples a curved segment
	LuaNumber arrowLen = 26;       // DESIGN: the arrowhead's length, elmos
	int moveMax = 256;             // DESIGN (MOVE_PV_MAX): the move preview's instances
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

// the distance from p to the segment a-b (not the endless line)
inline LuaNumber SegmentDistance(const P3& p, const P3& a, const P3& b) {
	const LuaNumber dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
	const LuaNumber len2 = dx * dx + dy * dy + dz * dz;
	LuaNumber t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy + (p.z - a.z) * dz) / len2 : 0;
	t = t < 0 ? 0 : (t > 1 ? 1 : t);
	const LuaNumber ex = p.x - (a.x + dx * t), ey = p.y - (a.y + dy * t), ez = p.z - (a.z + dz * t);
	return std::sqrt(ex * ex + ey * ey + ez * ez);
}

inline void SimplifySpan(const std::vector<P3>& pts, LuaNumber tol, size_t first, size_t last, std::vector<bool>& keep) {
	LuaNumber worst = 0;
	size_t wi = 0;
	for (size_t i = first + 1; i < last; ++i) {
		const LuaNumber d = SegmentDistance(pts[i], pts[first], pts[last]);
		if (d > worst) { worst = d; wi = i; }
	}
	if (worst > tol) {
		keep[wi] = true;
		SimplifySpan(pts, tol, first, wi, keep);
		SimplifySpan(pts, tol, wi, last, keep);
	}
}

// v, shortened to `most` when longer
inline P3 Limit(P3 v, LuaNumber most) {
	const LuaNumber len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	if (len > most && len > 0) { const LuaNumber k = most / len; v.x = v.x * k; v.y = v.y * k; v.z = v.z * k; }
	return v;
}

// a planned path's drawn points: simplified, then a curve through the kept nodes whose tangents are at most `smoothness` long
inline std::vector<P3> CurvePreview(const std::vector<P3>& pts, const PreviewLook& pl) {
	if (pts.size() < 3) return pts;
	std::vector<bool> keep(pts.size(), false);
	keep.front() = true; keep.back() = true;
	SimplifySpan(pts, pl.smoothness, 0, pts.size() - 1, keep);
	std::vector<P3> k;
	for (size_t i = 0; i < pts.size(); ++i) if (keep[i]) k.push_back(pts[i]);
	if (k.size() < 3) return k;
	std::vector<P3> out{k.front()};
	const auto minus = [](const P3& a, const P3& b) { return P3{a.x - b.x, a.y - b.y, a.z - b.z}; };
	for (size_t i = 0; i + 1 < k.size(); ++i) {
		const P3& p0 = k[i];
		const P3& p1 = k[i + 1];
		const P3 t0 = Limit(minus(p1, i > 0 ? k[i - 1] : p0), pl.smoothness);
		const P3 t1 = Limit(minus(i + 2 < k.size() ? k[i + 2] : p1, p0), pl.smoothness);
		for (int n = 1; n <= pl.curveSteps; ++n) {
			const LuaNumber s = static_cast<LuaNumber>(n) / pl.curveSteps, s2 = s * s, s3 = s2 * s;
			const LuaNumber a = 2 * s3 - 3 * s2 + 1, b = s3 - 2 * s2 + s, c = -2 * s3 + 3 * s2, d = s3 - s2;
			out.push_back(P3{a * p0.x + b * t0.x + c * p1.x + d * t1.x, a * p0.y + b * t0.y + c * p1.y + d * t1.y,
			                 a * p0.z + b * t0.z + c * p1.z + d * t1.z});
		}
	}
	return out;
}

// Cursor preview only. Never infer occupancy or alter the cached waypoints. Keep the
// sampled XZ bends when the arrow fits on the final raw edge and the whole line fits.
inline std::vector<P3> RoutedPreview(const std::vector<P3>& pts, const PreviewLook& pl, const RibbonLook& look, const Pow& pw) {
	auto previous = CurvePreview(pts, pl);
	if (pts.size() < 3 || pl.moveMax < 3 || pts.size() > static_cast<size_t>(pl.moveMax)) return previous;
	const auto distance = [&](const P3& a, const P3& b) {
		return std::sqrt(pw.Sq(b.x - a.x) + pw.Sq(b.z - a.z));
	};
	if (distance(pts[pts.size() - 2], pts.back()) < pl.arrowLen) return previous;

	std::vector<P3> line;
	line.reserve(pts.size());
	for (const P3& p: pts) {
		if (!line.empty() && p.x == line.back().x && p.z == line.back().z) continue;
		if (line.size() >= 2) {
			// Coalesce only axis-aligned forward runs, without an angular tolerance.
			const P3& a = line[line.size() - 2];
			const P3& b = line.back();
			const auto between = [](LuaNumber x, LuaNumber y, LuaNumber z) { return (x < y && y < z) || (z < y && y < x); };
			if ((a.x == b.x && b.x == p.x && between(a.z, b.z, p.z)) ||
			    (a.z == b.z && b.z == p.z && between(a.x, b.x, p.x))) line.pop_back();
		}
		line.push_back(p);
	}
	if (line.size() < 3) return previous;

	// Follow before removing redundant height samples. Keep one instance free for the head.
	const auto steps = [&](const std::vector<P3>& path) {
		int n = 0;
		for (size_t i = 1; i < path.size(); ++i) {
			const LuaNumber count = std::ceil(distance(path[i - 1], path[i]) / look.step);
			if (!(count < pl.moveMax - n)) return pl.moveMax;
			n += count > 1 ? static_cast<int>(count) : 1;
		}
		return n;
	};
	const int n = steps(line);
	// Reusing the already-read tail saves one terrain read. Allow one more than the previous total.
	if (n >= pl.moveMax || n > steps(previous) + 2) return previous;
	return line;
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

// The move preview's instances along pts (the end of the line carries the arrowhead), cut arrowLen short; half width pw0
// (ThinHalf of the subject's radius), the head three times as wide
template <typename H>
std::vector<Instance> MovePreview(const std::vector<P3>& pts, const std::array<float, 4>& col, bool animated, LuaNumber pw0, H height,
                                  const RibbonLook& look, const PreviewLook& pl, const Pow& pw) {
	std::vector<Instance> buf;
	if (pts.size() < 2) return buf;
	LuaNumber u = 0;
	const std::vector<FPt> f = Follow(pts, height, u, look.lift, look, pw);
	const LuaNumber headW = 3;                           // DESIGN: the arrowhead, x the line's half width
	EmitRibbon(buf, look, f, col, 0, pw0, animated, pl.arrowLen, false, 0);
	EmitArrow(buf, look, f, col, 0, pw0 * headW, pl.arrowLen, 0);
	if (static_cast<int>(buf.size()) > pl.moveMax) buf.resize(static_cast<size_t>(pl.moveMax));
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

inline bool Animated(int id) { return id == 15 || id == 16 || id == 39404; }   // Kinds' ANIMATED: patrol, fight, attack-move

// The unit the line is drawn for: the deepest (its collision volume's Z) of the selected units that are finished; -1: none.
// Info(id, depth): false when the unit cannot be it (unreadable, under construction)
template <typename Info>
int PreviewSubject(const std::vector<int>& selected, Info info) {
	int subject = -1;
	float deepest = 0.0f;
	for (const int id : selected) {
		float depth = 0.0f;
		if (info(id, depth) && depth > deepest) { deepest = depth; subject = id; }
	}
	return subject;
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
