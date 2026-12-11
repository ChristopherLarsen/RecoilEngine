/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: submarine dive height (03-119), engine-free and tested in Test/SubDive. A normal submarine holds its
// dive depth (normalY) and is lifted only to floor + clearance in shallows. A seabed-following submarine, once
// fully dived, instead rides floor + clearance at any depth, following the contour. Both heights are clamped at
// the surface (0). The caller owns the following condition (def-flagged, dive ordered, dive finished, target
// depth reached) and the clearance default (0.26 elmos for a following unit with no supcom_floor_clearance).

#ifndef KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H
#define KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H

namespace KT1::Core::SubDive {

// the target height in elmos (the surface is 0): following, floor + clearance clamped at the surface; otherwise
// the normal height lifted to floor + clearance in shallows, also clamped at the surface
inline float TargetHeight(float floorY, float normalY, float clearance, bool following)
{
	const float aboveFloor = floorY + clearance;

	if (following)
		return (aboveFloor < 0.0f) ? aboveFloor : 0.0f;

	const float lifted = (aboveFloor > normalY) ? aboveFloor : normalY;
	return (lifted < 0.0f) ? lifted : 0.0f;
}

} // namespace KT1::Core::SubDive

#endif
