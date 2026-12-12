/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the air movement damping factor of the original's CUnitMotion::CalcAirMovementDampingFactor (MOV-012 v7).
// Engine-free and tested in Test/AirMove. DesiredLen is the original's control-vector length: the goal distance
// (elmos) held to the formation top speed converted from elmos per frame. The damping factor holds that length to
// the formation top speed, the denominator is the length (floor 1.05 elmos/s), and the factor is the blueprint's
// KMove when the formation top speed is at or below it, else the top speed over the denominator, capped at
// KMoveDamping. TARGETCHASER units bypass it (exactly 1). All speeds are elmos per second. Our values: the floor and
// the defaults are 1.05 (near the original's 1).

#ifndef KT1_CORE_AIRMOVE_AIR_DAMPING_H
#define KT1_CORE_AIRMOVE_AIR_DAMPING_H

namespace KT1::Core::AirMove {

// the denominator's floor, elmos per second (near the original's 1)
inline constexpr float DENOMINATOR_FLOOR = 1.05f;
// the blueprint's KMove and KMoveDamping when the custom parameters are absent (near the original's 1)
inline constexpr float DEFAULT_KMOVE = 1.05f;
inline constexpr float DEFAULT_KMOVE_DAMPING = 1.05f;

// the original's desired horizontal velocity length, elmos per second: the goal distance held to the formation top
// speed (topSpeedPerFrame, elmos per frame, times the sim rate)
inline float DesiredLen(float goalDist, float topSpeedPerFrame, float stepsPerSecond) {
	const float formationTop = stepsPerSecond * topSpeedPerFrame;
	return (goalDist < formationTop) ? goalDist : formationTop;
}

inline float DampingFactor(float desiredLen, float formationTop, float kMove, float kMoveDamping, bool targetChaser) {
	if (targetChaser) return 1.0f;
	const float len = (desiredLen < formationTop) ? desiredLen : formationTop;
	const float denom = (len > DENOMINATOR_FLOOR) ? len : DENOMINATOR_FLOOR;
	if (formationTop <= denom) return kMove;
	const float ratio = formationTop / denom;
	return (ratio < kMoveDamping) ? ratio : kMoveDamping;
}

} // namespace KT1::Core::AirMove

#endif
