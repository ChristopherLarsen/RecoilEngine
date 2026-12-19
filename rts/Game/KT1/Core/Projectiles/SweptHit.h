/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: the swept collision along one tick's segment (07-042, CMB-016 v2): the earliest
// hit on the segment wins (the original stamps water, then terrain, then entities on one segment and
// keeps each stamp only when strictly closer). Engine-free: the handler passes the facts in. Lengths in
// elmos (= map units x elmosPerMu, 8 in the handler).

#ifndef KT1_CORE_PROJECTILES_SWEPTHIT_H
#define KT1_CORE_PROJECTILES_SWEPTHIT_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

// our values, near the original's (a 0.0105 mu short move, a 1.05 mu short sphere, a 1.05% line
// extension, a +0.52 mu^2 homing slack); elmos here, the slack scaled by elmosPerMu at use
constexpr float SHORT_MOVE_ELMOS = 0.084f;      // 0.0105 mu
constexpr float SHORT_SPHERE_ELMOS = 8.4f;      // 1.05 mu
constexpr float SEGMENT_EXTEND_FRAC = 0.0105f;  // 1.05%
constexpr float HOMING_SLACK_MU2 = 0.52f;       // mu^2

inline float HomingSlackSq(float elmosPerMu) { return HOMING_SLACK_MU2 * elmosPerMu * elmosPerMu; }

// under this move the original tests a sphere at the start point instead of sweeping the segment
inline bool ShortMove(float movedElmos) { return movedElmos < SHORT_MOVE_ELMOS; }

// DS-000010: the entity segment of one tick (the original's Projectile::CheckCollision): the move
// a -> a + d stretched SEGMENT_EXTEND_FRAC at both ends; under ShortMove a segment through the
// SHORT_SPHERE_ELMOS sphere at a (along d, or up when d is zero) stands in for the sphere test
inline void EntitySegment(V3 a, V3 d, V3& out0, V3& out1) {
	const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
	if (ShortMove(len)) {
		V3 u{0.0f, 1.0f, 0.0f};
		if (len > 0.0f) u = V3{d.x / len, d.y / len, d.z / len};
		const float r = SHORT_SPHERE_ELMOS;
		out0 = V3{a.x - u.x * r, a.y - u.y * r, a.z - u.z * r};
		out1 = V3{a.x + u.x * r, a.y + u.y * r, a.z + u.z * r};
		return;
	}
	const float f = SEGMENT_EXTEND_FRAC;
	out0 = V3{a.x - d.x * f, a.y - d.y * f, a.z - d.z * f};
	out1 = V3{a.x + d.x * (1.0f + f), a.y + d.y * (1.0f + f), a.z + d.z * (1.0f + f)};
}

// the squared distance from c to the segment a -> a + dir * (len along unit dir; dir need not be unit),
// with fracOut the closest point's fraction along it, clamped to [0, 1] (a NaN fraction stands for 1,
// the original's impact fraction); elmos^2
inline float SegmentPointDistSq(V3 a, V3 dir, float len, V3 c, float& fracOut) {
	const float dl = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
	const float ox = c.x - a.x, oy = c.y - a.y, oz = c.z - a.z;
	if (!(dl > 0.0f)) { fracOut = 1.0f; return ox * ox + oy * oy + oz * oz; }
	const float segLen = (len >= 0.0f) ? len : 0.0f;
	const float ux = dir.x / dl, uy = dir.y / dl, uz = dir.z / dl;
	float t = ox * ux + oy * uy + oz * uz;
	if (t != t) t = segLen;   // NaN: the far end, fraction 1 below
	t = std::clamp(t, 0.0f, segLen);
	const float dx = c.x - (a.x + ux * t), dy = c.y - (a.y + uy * t), dz = c.z - (a.z + uz * t);
	const float frac = (segLen > 0.0f) ? t / segLen : 0.0f;
	fracOut = (frac != frac) ? 1.0f : std::clamp(frac, 0.0f, 1.0f);
	return dx * dx + dy * dy + dz * dz;
}

// the distance along cur -> next where the move crosses the water plane (entering: not below, next
// under; leaving: below, next at or above), or -1 when it does not cross; elmos
inline float WaterCrossDist(V3 cur, V3 next, float waterY) {
	const bool enter = cur.y >= waterY && next.y < waterY;
	const bool exit = cur.y < waterY && next.y >= waterY;
	if (!enter && !exit) return -1.0f;
	const float dy = next.y - cur.y;   // entering falls, leaving rises: never 0 here
	const float t = (waterY - cur.y) / dy;
	const float dx = next.x - cur.x, dz = next.z - cur.z;
	return t * std::sqrt(dx * dx + dy * dy + dz * dz);
}

// the index of the earliest candidate (each carries a dist in elmos along the segment; a negative or
// NaN dist is no hit and never wins), or -1 when none does; strictly closer replaces, so a tie keeps
// the candidate listed first (the caller lists them in the incumbent order: water, terrain, entities)
template<class Cand>
int EarliestHit(const std::vector<Cand>& cands) {
	int best = -1;
	float bestDist = 0.0f;
	for (size_t i = 0; i < cands.size(); ++i) {
		const float d = cands[i].dist;
		if (!std::isfinite(d) || d < 0.0f) continue;
		if (best < 0 || d < bestDist) { best = static_cast<int>(i); bestDist = d; }
	}
	return best;
}

} // namespace KT1::Core::Projectiles

#endif
