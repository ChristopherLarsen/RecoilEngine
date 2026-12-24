/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: how far a shot moves in a step in which its velocity changes. Engine-free: CProjectile applies it.
// PARITY:faf-re projectile/Projectile.cpp:900-903 (:831 the old velocity, taken before it tracks or falls; :881-882 the new one is cut
// at the top speed first; :816-818 a bounce comes before both): a shot moves by the mean of the velocity it had and the one it has now, whatever
// changed it: its own acceleration, a turn, gravity. A velocity it is given (a launch, a deflection) is not such a change: no mean.
// A rule changes the velocity before the engine moves the shot, so what the new velocity alone would get wrong waits as a lag.

#ifndef KT1_CORE_PROJECTILES_MEANMOVE_H
#define KT1_CORE_PROJECTILES_MEANMOVE_H

#include <algorithm>
#include <limits>

#include "Game/KT1/Core/Projectiles/ProjectileMath.h"

namespace KT1::Core::Projectiles {

constexpr float NO_CEILING = std::numeric_limits<float>::infinity();

// the velocity before the step, from the present one and the lag a rule left
inline V3 StartOf(const V3& now, const V3& lag) { return {now.x + 2 * lag.x, now.y + 2 * lag.y, now.z + 2 * lag.z}; }

inline V3 MeanMove(const V3& was, const V3& now) { return {(was.x + now.x) * 0.5f, (was.y + now.y) * 0.5f, (was.z + now.z) * 0.5f}; }   // the mean

// what the mean move adds to a move by the new velocity; y: the shot's height, which the move does not take above the ceiling
inline V3 LagOf(const V3& was, const V3& now, float y = 0, float ceiling = NO_CEILING) {
	const V3 mean = MeanMove(was, now);
	return {mean.x - now.x, std::min(mean.y, ceiling - y) - now.y, mean.z - now.z};
}

} // namespace KT1::Core::Projectiles

#endif
