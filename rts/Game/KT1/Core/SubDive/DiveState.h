/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a submarine's dive ends early on a shallow floor (03-071/081/084), engine-free and tested in
// Test/SubDive/DiveStateTest.cpp. The water above floor + clearance is the most a dive can reach. A dive whose
// target is deeper than that ends once the current depth reaches it: the unit then counts as dived (the "sub"
// layer) and holds that depth, instead of waiting out the full dive time at the floor.

#ifndef KT1_CORE_SUBDIVE_DIVE_STATE_H
#define KT1_CORE_SUBDIVE_DIVE_STATE_H

namespace KT1::Core::SubDive {

// elmos of depth (positive down, the surface is 0) a dive can reach above floorY (negative under water)
inline float AvailableDepth(float floorY, float clearance)
{
	const float d = -(floorY + clearance);
	return (d > 0.0f) ? d : 0.0f;
}

// true when a dive in progress should end now: diving down, the floor leaves less depth than the target, and the
// current depth has reached what the floor leaves
inline bool FloorEndsDive(bool submerging, float depthNow, float depthTo, float floorY, float clearance)
{
	if (!submerging)
		return false;
	const float avail = AvailableDepth(floorY, clearance);
	return (avail < depthTo && depthNow >= avail);
}

} // namespace KT1::Core::SubDive

#endif
