/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: collision-beam reach, sweep and length (07-007, CMB-013 partial). Engine-free:
// the weapon passes the override, the range, the muzzle and direction, and the traced hit distances in.
// Lengths in elmos, the gate in sim ticks.

#ifndef KT1_CORE_PROJECTILES_BEAMLENGTH_H
#define KT1_CORE_PROJECTILES_BEAMLENGTH_H

#include <cmath>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

// the beam's reach: the blueprint override when it is positive, else the fallback (the weapon range);
// a non-positive or NaN override falls back, as the original's ordered compare does
inline float ResolveReach(float overrideLength, float fallback) {
	return (overrideLength > 0.0f) ? overrideLength : fallback;
}

// the swept segment length for a beam from start along dir (the bone's unit forward) to its reach:
// scaled by the reach over the segment's planar (XZ) length, capped, so a near-vertical beam sweeps
// far; a segment with almost no planar part sweeps at unit scale
inline float SweepLength(V3 start, V3 dir, float reach) {
	const V3 reachEnd{start.x + dir.x * reach, start.y + dir.y * reach, start.z + dir.z * reach};
	const float dx = start.x - reachEnd.x, dz = start.z - reachEnd.z;
	const float planar = std::sqrt(dx * dx + dz * dz);
	float scale;
	if (!(planar > 0.0011f)) {
		scale = 1.0f;
	} else {
		scale = reach / planar;
		if (scale > 5.05f)
			scale = 5.05f;
	}
	return scale * reach;
}

// the stored beam length from the nearest entity and surface distances (-1 = none): the reach when
// neither hits; a surface only wins when strictly closer than the current length, so a tie keeps the
// entity (and a surface past the reach loses to the reach when no entity was hit)
inline float ResolveLength(float entityDist, float surfaceDist, float reach) {
	float length = reach;
	if (entityDist >= 0.0f)
		length = entityDist;
	if (surfaceDist >= 0.0f && length > surfaceDist)
		length = surfaceDist;
	return length;
}

// is a collision check due this tick: the counter (preloaded to the interval on enable, reset to 0
// after a check, else incremented each tick) must have reached the interval; never when disabled or
// the launcher is dead. The period is interval + 1 ticks, and interval 0 is due every tick.
inline bool Due(int interval, int counter, bool enabled, bool alive) {
	return enabled && alive && counter >= interval;
}

} // namespace KT1::Core::Projectiles

#endif
