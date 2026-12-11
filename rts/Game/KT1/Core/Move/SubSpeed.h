/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the submerged speed factor (03-121). No engine include: tested engine-free (Test/Move).
// A submarine moves at its top speed surfaced and while diving or surfacing; once the dive has
// finished (submergedDone) its top speed is scaled by the def's multiplier, clamped so a bad
// value can never stop the unit.

#ifndef KT1_CORE_MOVE_SUBSPEED_H
#define KT1_CORE_MOVE_SUBSPEED_H

namespace KT1::Core::Move {

inline constexpr float SUB_SPEED_MIN = 0.01f;   // DESIGN: the smallest submerged fraction of the top speed

// the factor on the top speed: mult once submerged and settled, else exactly 1
inline float SubSpeedFactor(bool submergedDone, float mult) {
	if (!submergedDone)
		return 1.0f;
	return (mult < SUB_SPEED_MIN)? SUB_SPEED_MIN: mult;
}

} // namespace KT1::Core::Move

#endif
