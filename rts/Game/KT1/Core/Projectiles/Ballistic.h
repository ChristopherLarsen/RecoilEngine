/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: the cannon's launch speed for a shell that moves in whole frames (HIT-GROUND, INT-I1-GROUND).
// A shell adds gravity to its speed and then moves (CProjectile::Update), so after n frames it has fallen
// g * n * (n + 1) / 2, not the g * n^2 / 2 of the smooth parabola the aim solves. Its positions are those of the
// smooth parabola launched with vy + g / 2. Aimed with the smooth solution, a low shot lands short of the point (a
// tank shell 2 to 5 elmos at 85 to 170 elmos): a ground attack on a structure then strikes the terrain before the
// structure's box. The original's shell lands on the clicked point (PARITY: faf-re CAiTarget::GetTargetPosGun gives
// a ground target's point unchanged to the aim). Engine-free: CCannon::CalcWantedDir applies it.

#ifndef KT1_CORE_PROJECTILES_BALLISTIC_H
#define KT1_CORE_PROJECTILES_BALLISTIC_H

namespace KT1::Core::Projectiles {

// the vertical launch speed that makes a shell stepped per frame pass through the point the smooth solution aims at:
// vy is that solution's vertical speed, g the gravity per frame^2 (negative: down); elmos per frame
inline float SteppedLaunchVy(float vy, float g) { return vy - 0.5f * g; }

} // namespace KT1::Core::Projectiles

#endif
