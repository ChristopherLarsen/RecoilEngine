/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: the original's range check of a gun (TargetSolutionStatusGun): on the map plane, from the unit's position
// to the target's position, the full MaxRadius included. Not from the turret, and not to the point the shot is led to.
// PARITY: moho/unit/core/UnitWeapon.cpp:289-308 (the check), 3451 and moho/ai/CAiTarget.cpp:419-422 (the target's own
// position when the gun fires). No engine include.

#ifndef KT1_CORE_TARGETING_RANGE_GATE_H
#define KT1_CORE_TARGETING_RANGE_GATE_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Targeting {

inline bool InPlaneRange(float fromX, float fromZ, float toX, float toZ, float range) {
	const float dx = toX - fromX, dz = toZ - fromZ;
	return dx * dx + dz * dz <= range * range;
}

// Recoil rounds a laser's range down to whole steps of flight; a gun with the original's range check keeps the full number
// (its shots have a lifetime of their own)
inline float LaserRange(float range, float speedPerStep, bool planeRange) {
	return planeRange ? range : std::max(1.0f, std::floor(range / speedPerStep)) * speedPerStep;
}

// a beam starts at the muzzle: it is longer by the muzzle's distance from the unit, so it reaches all that passes the check
inline float BeamReach(float range, float unitX, float unitZ, float muzzleX, float muzzleZ, bool planeRange) {
	const float dx = muzzleX - unitX, dz = muzzleZ - unitZ;
	return planeRange ? range + std::sqrt(dx * dx + dz * dz) : range;
}

} // namespace KT1::Core::Targeting

#endif
