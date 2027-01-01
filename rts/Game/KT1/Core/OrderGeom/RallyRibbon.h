/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom RallyRibbon: a factory's rally line (playtest 1290 bug 7, OWNER CHOICE 2026-12-31 "B, fading ribbon"). It starts
// at the edge of the factory's footprint, thin and clear, grows wider and denser along its whole length through every rally
// point, and ends at the outer edge of the rally mark's circle (RallyDecal.h). Engine-free; drawn by Draw/OrderLines/RibbonPreviewDraw.cpp.

#ifndef KT1_CORE_ORDERGEOM_RALLY_RIBBON_H
#define KT1_CORE_ORDERGEOM_RALLY_RIBBON_H

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonGeom.h"

namespace KT1 {
namespace Core {
namespace OrderGeom {

struct RallyRibbonLook {
	LuaNumber half0 = 0.35f;      // DESIGN: half width at the factory, elmos
	LuaNumber half1 = 0.65f;      // DESIGN: half width at the circle
	LuaNumber px1 = 1.25f;        // DESIGN: the circle end is at least this half width on screen, px; the start in the same proportion
	LuaNumber alpha = 0.68f;      // DESIGN: opacity at the circle (0 at the factory)
	LuaNumber rise = 1.1f;        // DESIGN: opacity rises with this power of the distance
	LuaNumber step = 8;           // DESIGN: elmos between ground samples, longer on a line of more than maxSteps
	int maxSteps = 256;           // DESIGN
	LuaNumber lift = 3;           // DESIGN: elmos above the ground
	LuaNumber liftEnd = 0.6f;     // the mark's own lift, so the two meet at every camera tilt
	LuaNumber settle = 24;        // DESIGN: elmos before the end over which the lift comes down
	LuaNumber miter = 2;          // DESIGN: a bend widens the line at most this much
	LuaNumber least = 1;          // DESIGN: a shorter line is not drawn, elmos
};

// a footprint: its centre, the unit's forward direction (a unit vector) and half its sizes across and along it
struct RallyBox {
	LuaNumber x = 0, z = 0;
	LuaNumber fx = 0, fz = 1;
	LuaNumber halfX = 0, halfZ = 0;

	bool Inside(LuaNumber px, LuaNumber pz) const {
		const LuaNumber dx = px - x, dz = pz - z;
		return std::fabs(dx * fz - dz * fx) <= halfX && std::fabs(dx * fx + dz * fz) <= halfZ;
	}
	// the share of a to b (a inside) at which the line leaves the box
	LuaNumber Leave(const P3& a, const P3& b) const {
		const LuaNumber ax = a.x - x, az = a.z - z, dx = b.x - a.x, dz = b.z - a.z;
		LuaNumber t = 1;
		const auto side = [&t](LuaNumber at, LuaNumber d, LuaNumber half) {
			if (d != 0) t = std::min(t, ((d > 0 ? half : -half) - at) / d);
		};
		side(ax * fz - az * fx, dx * fz - dz * fx, halfX);
		side(ax * fx + az * fz, dx * fx + dz * fz, halfZ);
		return std::max(t, static_cast<LuaNumber>(0));
	}
};

inline P3 Between(const P3& a, const P3& b, LuaNumber t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

// pts (the factory's centre, then its rally points) cut to what is drawn: from where the line first leaves the box to where it
// last enters the circle of radius r round the last point; empty when nothing is left
inline std::vector<P3> RallyCut(const std::vector<P3>& pts, const RallyBox& box, LuaNumber r) {
	std::vector<P3> out;
	if (pts.size() < 2) return out;
	size_t i = 1;
	while (i < pts.size() && box.Inside(pts[i].x, pts[i].z)) ++i;
	if (i == pts.size()) return out;
	out.push_back(Between(pts[i - 1], pts[i], box.Leave(pts[i - 1], pts[i])));
	out.insert(out.end(), pts.begin() + static_cast<std::ptrdiff_t>(i), pts.end());
	const P3 c = pts.back();
	const auto far2 = [&c](const P3& p) { return (p.x - c.x) * (p.x - c.x) + (p.z - c.z) * (p.z - c.z); };
	while (!out.empty() && far2(out.back()) <= r * r) {
		const P3 in = out.back();
		out.pop_back();
		if (out.empty() || far2(out.back()) <= r * r) continue;
		// the crossing nearest the inner point: |in + t (o - in) - c| = r
		const P3 o = out.back();
		const LuaNumber ix = in.x - c.x, iz = in.z - c.z, dx = o.x - in.x, dz = o.z - in.z;
		const LuaNumber qa = dx * dx + dz * dz, qb = ix * dx + iz * dz, qc = ix * ix + iz * iz - r * r;
		out.push_back(Between(in, o, (-qb + std::sqrt(std::max(qb * qb - qa * qc, static_cast<LuaNumber>(0)))) / qa));
		break;
	}
	if (out.size() < 2) out.clear();
	return out;
}

struct RallyVertex { LuaNumber x = 0, y = 0, z = 0, a = 0; };

// The strip of a cut line, appended as left and right vertices in turn; returns the vertices added. epp: elmos per screen pixel
// (0: unknown); width and opacity: the player's line options.
template <typename H>
int RallyStrip(const std::vector<P3>& cut, H height, const RallyRibbonLook& look, LuaNumber epp, LuaNumber width, LuaNumber opacity,
               const Pow& pw, std::vector<RallyVertex>& out) {
	LuaNumber total = 0;
	for (size_t i = 1; i < cut.size(); ++i) total += std::hypot(cut[i].x - cut[i - 1].x, cut[i].z - cut[i - 1].z);
	if (total < look.least) return 0;
	struct Sample { LuaNumber x, z, u; };
	std::vector<Sample> s{{cut[0].x, cut[0].z, 0}};
	const LuaNumber step = std::max(look.step, total / static_cast<LuaNumber>(look.maxSteps));
	LuaNumber u = 0;
	for (size_t i = 1; i < cut.size(); ++i) {
		const LuaNumber len = std::hypot(cut[i].x - cut[i - 1].x, cut[i].z - cut[i - 1].z);
		if (len < static_cast<LuaNumber>(1e-3)) continue;       // the same place ordered twice
		const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
		for (int k = 1; k <= n; ++k) {
			const LuaNumber t = static_cast<LuaNumber>(k) / static_cast<LuaNumber>(n);
			s.push_back({cut[i - 1].x + (cut[i].x - cut[i - 1].x) * t, cut[i - 1].z + (cut[i].z - cut[i - 1].z) * t, u + len * t});
		}
		u += len;
	}
	const LuaNumber grow = width * std::max(static_cast<LuaNumber>(1), look.px1 * epp / look.half1);
	const size_t first = out.size();
	for (size_t i = 0; i < s.size(); ++i) {
		const Sample& a = s[i > 0 ? i - 1 : i];
		const Sample& b = s[i];
		const Sample& c = s[i + 1 < s.size() ? i + 1 : i];
		const auto unit = [](LuaNumber& x, LuaNumber& z) { const LuaNumber l = std::hypot(x, z); if (l > 0) { x /= l; z /= l; } return l; };
		LuaNumber ix = b.x - a.x, iz = b.z - a.z, ox = c.x - b.x, oz = c.z - b.z;
		if (unit(ix, iz) <= 0) { ix = ox; iz = oz; unit(ix, iz); }
		if (unit(ox, oz) <= 0) { ox = ix; oz = iz; }
		LuaNumber mx = ix + ox, mz = iz + oz;
		if (unit(mx, mz) < static_cast<LuaNumber>(1e-3)) { mx = ix; mz = iz; }   // straight back: no miter
		const LuaNumber dot = std::max(mx * ix + mz * iz, 1 / look.miter);
		const LuaNumber t = std::min(b.u / u, static_cast<LuaNumber>(1));
		const LuaNumber w = (look.half0 + (look.half1 - look.half0) * t) * grow / dot;
		const LuaNumber down = std::min((u - b.u) / look.settle, static_cast<LuaNumber>(1));
		const LuaNumber lift = look.liftEnd + (look.lift - look.liftEnd) * std::max(down, static_cast<LuaNumber>(0));
		const LuaNumber alpha = look.alpha * opacity * pw.pow(t, look.rise);
		for (const LuaNumber side : {static_cast<LuaNumber>(-1), static_cast<LuaNumber>(1)}) {
			const LuaNumber x = b.x - mz * w * side, z = b.z + mx * w * side;
			out.push_back({x, std::max(static_cast<LuaNumber>(height(x, z)), static_cast<LuaNumber>(0)) + lift, z, alpha});
		}
	}
	return static_cast<int>(out.size() - first);
}

} // namespace OrderGeom
} // namespace Core
} // namespace KT1

#endif
