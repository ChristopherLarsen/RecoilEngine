/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a submarine's dive ends early on a shallow floor (03-071/081/084), engine-free and tested in
// Test/SubDive/DiveStateTest.cpp. The water above floor + clearance is the most a dive can reach. A dive whose
// target is deeper than that ends once the current depth reaches it: the unit then counts as dived (the "sub"
// layer) and holds that depth, instead of waiting out the full dive time at the floor.

#ifndef KT1_CORE_SUBDIVE_DIVE_STATE_H
#define KT1_CORE_SUBDIVE_DIVE_STATE_H

namespace KT1::Core::SubDive {

// 03-122: a built hull stays surfaced until the completion order. Direct spawns keep their initial depth.
inline bool StartSubmerged(bool requested, bool beingBuilt, bool diveOnCompletion) {
	return requested && !(beingBuilt && diveOnCompletion);
}

// 03-085/121: Down starts the restrictions and Top releases them. Layer queries alone
// cannot distinguish a descending hull from one that is still at the surface.
inline bool BelowSurface(bool ordered, bool changing) {
	return ordered || changing;
}

// MOV-011 R4: the layer changes on the first frame at the destination depth. Run the height update
// on that frame too, even if surfacing from shallow water took a fractional number of frames.
struct DiveTiming { bool changing; bool needsUpdate; };

inline DiveTiming Timing(int elapsed, float duration) {
	if (duration <= 0.0f) return {false, false};
	return {static_cast<float>(elapsed) < duration, static_cast<float>(elapsed - 1) < duration};
}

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
