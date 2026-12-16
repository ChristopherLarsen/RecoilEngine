/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the submerged speed factor (03-121). No engine include: tested engine-free (Test/Move).
// A submarine uses its multiplier from the start of the dive until fully surfaced.

#ifndef KT1_CORE_MOVE_SUBSPEED_H
#define KT1_CORE_MOVE_SUBSPEED_H

namespace KT1::Core::Move {

inline constexpr float SUB_SPEED_MIN = 0.01f;   // DESIGN: the smallest submerged fraction of the top speed

inline float SubSpeedFactor(bool belowSurface, float mult) {
	if (!belowSurface)
		return 1.0f;
	return (mult < SUB_SPEED_MIN)? SUB_SPEED_MIN: mult;
}

} // namespace KT1::Core::Move

#endif
