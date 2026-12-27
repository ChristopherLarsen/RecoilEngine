/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the heading a unit on its way steers for (RR trial 3, BACKUP-NEAR). Engine-free, tested in Test/Move.

#ifndef KT1_CORE_MOVE_STEER_NOW_H
#define KT1_CORE_MOVE_STEER_NOW_H

namespace KT1::Core::Move {

// The temporary ramp target is two map squares beyond the wall (Rally::WaysOut).
// A slow update can arrive just as the centre crosses the wall. Let a moving
// product clear one more square before a path can turn it back. Never keep
// a stopped unit, a ship, or a direct goal on raw movement for this.
inline bool FinishingRamp(bool temporary, bool ship, float dx, float dz, float vx, float vz, float square) {
	const float rem = dx * dx + dz * dz;
	// DESIGN: bound the approach to the last three squares including lateral drift.
	return temporary && !ship && rem > square * square && rem <= 9.0f * square * square && dx * vx + dz * vz > 0.0f;
}

// answer: the avoidance's direction, worked out for `asked`, the wanted direction it was given, a step or part of one ago. now: the wanted
// direction of this step. nose: where it faces. The avoidance's turn off its question is kept; without a direction it keeps its nose
template<typename Dir, typename ToHeading>
short SteerHeading(const Dir& asked, const Dir& answer, const Dir& now, const Dir& nose, ToHeading&& heading, bool factoryRollout) {
	// Inside its producer the unit follows the raw exit leg, including a temporary ramp point.
	// Keep the original heading from the avoidance pass until the handoff to normal steering.
	if (factoryRollout) return heading(answer);

	const auto none = [](const Dir& d) { return d.x == 0.0f && d.z == 0.0f; };
	if (none(now)) return heading(nose);
	const short turn = (none(asked) || none(answer)) ? short(0) : short(heading(answer) - heading(asked));
	return short(heading(now) + turn);
}

} // namespace KT1::Core::Move

#endif
