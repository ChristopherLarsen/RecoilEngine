/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: the cannon's launch speed for a shell that moves in whole frames (HIT-GROUND, INT-I1-GROUND).
// A shell adds gravity to its speed and then moves (CProjectile::Update), so after n frames it has fallen
// g * n * (n + 1) / 2, not the g * n^2 / 2 of the smooth parabola the aim solves. Its positions are those of the
// smooth parabola launched with vy + g / 2. Aimed with the smooth solution, a low shot lands short of the point (a
// tank shell 2 to 5 elmos at 85 to 170 elmos): a ground attack on a structure then strikes the terrain before the
// structure's box. The original's shell lands on the clicked point (PARITY: faf-re CAiTarget::GetTargetPosGun gives
// a ground target's point unchanged to the aim). Engine-free: CCannon::CalcWantedDir applies it.
// Also the short-shot launch speed both arcs use (PARITY:BAL-MV): CCannon for its aim, line of fire, lead time and
// launch, ProjectileMath.h for a high shell.

#ifndef KT1_CORE_PROJECTILES_BALLISTIC_H
#define KT1_CORE_PROJECTILES_BALLISTIC_H

#include <cmath>

namespace KT1::Core::Projectiles {

// the vertical launch speed that makes a shell stepped per frame pass through the point the smooth solution aims at:
// vy is that solution's vertical speed, g the gravity per frame^2 (negative: down); elmos per frame
inline float SteppedLaunchVy(float vy, float g) { return vy - 0.5f * g; }

// closer than reduceDist the launch speed v falls with the square root of the distance over it (PARITY:BAL-MV: faf-re
// CAimManipulator.cpp by the horizontal distance, RUnitBlueprint.cpp by the straight one at launch); 0 = no such rule
inline float ShortShotSpeed(float v, float dist, float reduceDist) {
	return reduceDist > dist && dist > 0 ? v * std::sqrt(dist / reduceDist) : v;
}

// a shell whose weapon states no life lives this long, seconds (PARITY: faf-re RProjectileBlueprint.cpp:115, Lifetime 15; Projectile.cpp:441-447).
// It was twice the flight from the barrel as it points at the shot: a high shell is then sent up its own steep arc, and
// burst in the air above its gun when the barrel was still low (film L21727: the T1 mortar, 70 frames after each shot)
constexpr float SHELL_LIFE_S = 15;

// does any arc of speed v under gravity g (negative: down) pass through the point dist away and dy up. A slowed shot can
// fail this up a steep slope inside its range; the original then has no aim and does not fire (PARITY:BAL-ARC)
inline bool ArcReaches(float v, float g, float dist, float dy) {
	const float vsq = v * v;
	return vsq * vsq + 2 * vsq * g * dy - g * g * dist * dist >= 0;
}

} // namespace KT1::Core::Projectiles

#endif
