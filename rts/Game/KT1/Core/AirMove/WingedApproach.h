/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how a winged aircraft that is not fighting nears a point (MO3, MO8d). Engine-free, tested in Test/AirMove.
// PARITY: faf-re unit/CUnitMotion.cpp:3052-3118 (CalcWingedOrientation), 3880-3895 (the way left, held to the top speed), 2928-2962
// (the damping), 3548-3550: it wants to fly no faster than the way left a second, times how well its nose points there, a half at
// least; where that is under StartTurnDistance it no longer flies along its nose but straight onto the point. At its top speed all the
// way, as ours flew, a point inside its turning circle is never reached: a scout went round it for good.

#ifndef KT1_CORE_AIRMOVE_WINGED_APPROACH_H
#define KT1_CORE_AIRMOVE_WINGED_APPROACH_H

#include <algorithm>

#include "Game/KT1/Core/AirMove/AirDamping.h"

namespace KT1::Core::AirMove {

inline constexpr float LEAST_TURN_SHARE = 0.5f;   // PARITY: CUnitMotion.cpp:3083

struct WingedAim {
	float speed = 0;       // wanted, elmos a step
	float rate = 0;        // the share of the gap closed a step is 1 - exp(-rate)
	bool straight = false; // onto the point, whichever way the nose is: a point near by, or a top speed under StartTurnDistance
};

// dist: elmos to the point. topPerStep: elmos a step. align: the cosine between the nose and the way there. through: a further travel
// order follows, so it does not slow for the way left (PARITY: mAlwaysUseTopSpeed)
inline WingedAim ApproachPoint(float dist, float topPerStep, float align, bool through, float startTurn, float kMove, float kMoveDamping, bool chaser, float stepsPerSecond) {
	const float top = topPerStep * stepsPerSecond;
	const float len = through ? top : DesiredLen(dist, topPerStep, stepsPerSecond);
	const float factor = DampingFactor(len, top, kMove, kMoveDamping, chaser);
	WingedAim a;
	a.straight = len < startTurn;
	const float share = a.straight ? 1.0f : std::max(LEAST_TURN_SHARE, align);
	a.speed = std::min(top, len * share * (factor > 0.0f ? kMove / factor : 1.0f)) / stepsPerSecond;
	a.rate = factor / stepsPerSecond;
	return a;
}

// Which way the nose turns while it flies straight onto its point, and for a hovering aircraft always: to the point, and within
// StartTurnDistance of it to the way it set out on (PARITY: CUnitMotion.cpp:3113, 3943-3971 near, 4003 far; stored by an order to a point
// further than that, 1232-1247). The nose left as it was, a plane held to a slow group's speed flew its whole way tail first.
inline bool NoseToPoint(float dist, float startTurn) { return dist > startTurn; }

} // namespace KT1::Core::AirMove

#endif
