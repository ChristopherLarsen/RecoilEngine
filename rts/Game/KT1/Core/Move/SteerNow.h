/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Move: SteerNow - what an order's first steps steer by at fewer than 30 steps a second (BACKUP-NEAR, TIME-TO-SPEED, FOOTLINE,
// BODY-RATE). At 30 all of it is off: the heading, the point and the turn rate are the ones before this file, to the bit.

#ifndef KT1_CORE_MOVE_STEER_NOW_H
#define KT1_CORE_MOVE_STEER_NOW_H

#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Move {

// a step is long enough for the first one to matter: a turn the wrong way, or a wait of whole steps for the path
constexpr bool SteersNow(int32_t stepsPerSecond) { return stepsPerSecond < PerStep::SET_AT; }

// The direction to turn to. answer: the avoidance's, worked out before this step's waypoint: a new order's first step gets the last order's
// direction, or none. now: this step's wanted direction. nose: where it faces. held: the answer stands at any rate (the stock weave,
// which really turns it aside; the way out of the own factory), but no answer yet is no direction: the unit keeps its nose. Taken as one it
// is a turn to the west (GetHeadingFromVector of nothing): 5.5 degrees in a new ship's first step at 10, its hull onto the dock (1.8 at 30)
template<typename Dir>
constexpr const Dir& SteerBy(int32_t stepsPerSecond, bool held, const Dir& answer, const Dir& now, const Dir& nose) {
	if (!SteersNow(stepsPerSecond)) return answer;
	if (held) return (answer.x == 0.0f && answer.z == 0.0f) ? nose : answer;
	return (now.x == 0.0f && now.z == 0.0f) ? nose : now;
}

// The path was asked for and is not answered yet: no point is chosen, and it looks again in the next step
constexpr bool PathPending(int32_t stepsPerSecond, bool noPoints) { return SteersNow(stepsPerSecond) && noPoints; }

} // namespace KT1::Core::Move

#endif
