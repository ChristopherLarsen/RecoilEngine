/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: foot planting (the FootPlant manipulator of the original: a detector per foot bone and a plant
// controller that only exists when foot, knee and hip are all present). Engine-free: the caller samples the three
// joints and the terrain, this finds the hip and knee rolls that drop the foot toward the ground, half the remaining
// gap by the thigh and half by the shin. Positions are elmos in any frame whose y is up; forwardXZ is the unit's
// forward in x/z (not necessarily normalised: only the sign of the shin leading along it is read).

#ifndef KT1_CORE_UNITSCRIPT_FOOTPLANT_H
#define KT1_CORE_UNITSCRIPT_FOOTPLANT_H

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/SyncMath.h"

namespace KT1::Core::UnitScript {

struct FootPoint {
	float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct FootPlantDelta {
	float hipDelta = 0.0f, kneeDelta = 0.0f;   // radians to add to the hip target, and to turn the knee by
};

namespace FootDetail {

constexpr float HALF_GAP = 0.5f;                          // DESIGN: half the remaining gap by thigh, half by shin
constexpr float HALF_TURN = 3.14159265358979323846f;      // DESIGN: pi, for the shin pitch measured from the horizontal

inline float Length(FootPoint a, FootPoint b) {
	const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// a segment's pitch: arccos of its vertical drop over its length, clamped into acos's range
inline float PitchOf(float drop, float length) {
	return length > 0.0f ? SyncMath::Acos(std::clamp(drop / length, -1.0f, 1.0f)) : 0.0f;
}

// a segment's desired pitch once its drop grows by `extra`, capped at the segment's length
inline float DesiredPitch(float drop, float length, float extra) {
	return PitchOf(std::min(drop + extra, length), length);
}

} // namespace FootDetail

// the plant rolls for one leg: `groundY` is the terrain at the foot, `maxFallElmos` how far below the foot the
// target may lie (0: the foot itself; the big walkers' -2.1 elmos), `straight` the effective StraightLegs (the
// original's `or true` makes it always true: the caller passes true), forwardXZ the unit's forward in x/z
inline FootPlantDelta FootPlant(FootPoint hip, FootPoint knee, FootPoint foot, float groundY, float maxFallElmos,
	bool straight, float forwardX, float forwardZ) {
	using namespace FootDetail;
	const float thighLen = Length(hip, knee), shinLen = Length(knee, foot);
	if (thighLen <= 0.0f || shinLen <= 0.0f) return {};
	// the target height: the terrain, but never more than MaxFootFall below the foot
	const float target = std::max(groundY, foot.y + maxFallElmos);
	const float halfGap = (foot.y - target) * HALF_GAP;
	const float thighDrop = std::fabs(hip.y - knee.y), shinDrop = std::fabs(knee.y - foot.y);   // magnitudes, as the original
	// the thigh takes half the gap: the hip rolls back by the pitch change, the knee rolls with it by the same,
	// which leaves the shin's pitch on the swung pose the sampled one
	const float thighDelta = DesiredPitch(thighDrop, thighLen, halfGap) - PitchOf(thighDrop, thighLen);
	FootPlantDelta out;
	out.hipDelta = -thighDelta;
	out.kneeDelta = thighDelta;
	// the shin takes the other half, on the swung pose, and rolls by -(desired-current) in its lane's pitch: the
	// plain acos lane when the shin leads along the forward and the legs are not straight, else the mirrored lane
	// (its pitch from the horizontal, pi/2-acos)
	const bool foldForward = (foot.x - knee.x) * forwardX + (foot.z - knee.z) * forwardZ > 0.0f && !straight;
	const float halfPi = HALF_TURN / 2;
	const float currentShinPitch = foldForward ? PitchOf(shinDrop, shinLen) : halfPi - PitchOf(shinDrop, shinLen);
	const float desiredShinPitch = foldForward ? DesiredPitch(shinDrop, shinLen, halfGap)
		: halfPi - DesiredPitch(shinDrop, shinLen, halfGap);
	const float shinRoll = -(desiredShinPitch - currentShinPitch);
	out.kneeDelta += shinRoll;
	return out;
}

// The foot of a leg without a knee: it turns back by the leg's swing, so the sole stays level. Tipped up instead, as a leg that bends
// lifts its foot, the straight leg would push the toe through the ground (playtest bug 10).
inline float LevelFoot(float legSwing) { return -legSwing; }

} // namespace KT1::Core::UnitScript

#endif
