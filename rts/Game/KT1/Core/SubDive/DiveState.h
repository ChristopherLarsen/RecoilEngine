/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a submarine's dive ends early on a shallow floor (03-071/081/084), engine-free and tested in
// Test/SubDive/DiveStateTest.cpp. The water above floor + clearance is the most a dive can reach. A dive whose
// target is deeper than that ends once the current depth reaches it: the unit then counts as dived (the "sub"
// layer) and holds that depth, instead of waiting out the full dive time at the floor.

#ifndef KT1_CORE_SUBDIVE_DIVE_STATE_H
#define KT1_CORE_SUBDIVE_DIVE_STATE_H

#include <cmath>

namespace KT1::Core::SubDive {

// PARITY (audit-dive-surface): the original moves a diving or surfacing hull each 10 Hz tick by
// max(0.01, 0.1 * sin(pi * phase)) map units, phase the fraction of the move done, folded at the middle, the same
// both ways. The total time is given (supcom_dive_time, from that same loop), so this maps the time fraction u (0..1)
// to the depth fraction by replaying the loop for a move of depthMu map units and interpolating between its ticks.
inline float SineFraction(float u, float depthMu)
{
	if (u <= 0.0f) return 0.0f;
	if (u >= 1.0f || depthMu <= 0.0f) return 1.0f;
	constexpr float PI = 3.14159265f;
	constexpr int MAX_TICKS = 4096;
	// first pass: the tick count of the whole move
	int n = 0;
	for (float s = 0.0f; s < depthMu && n < MAX_TICKS; ++n) {
		float ph = s / depthMu; if (ph > 0.5f) ph = 1.0f - ph;
		s = std::fmin(depthMu, s + std::fmax(0.01f, 0.1f * std::sin(ph * PI)));
	}
	if (n <= 0) return 1.0f;
	const float at = u * static_cast<float>(n);
	const int whole = static_cast<int>(at);
	float s = 0.0f, prev = 0.0f;
	for (int i = 0; i <= whole && i < n; ++i) {
		prev = s;
		float ph = s / depthMu; if (ph > 0.5f) ph = 1.0f - ph;
		s = std::fmin(depthMu, s + std::fmax(0.01f, 0.1f * std::sin(ph * PI)));
	}
	const float frac = at - static_cast<float>(whole);
	return (prev + (s - prev) * frac) / depthMu;
}

// 03-122: a built hull stays surfaced until the completion order. Direct spawns keep their initial depth.
inline bool StartSubmerged(bool requested, bool beingBuilt, bool diveOnCompletion) {
	return requested && !(beingBuilt && diveOnCompletion);
}

// PARITY: the Seraphim destroyer and mobile sonar (supcom_dive_on_completion) take a dive order when a builder finishes
// them; one that is spawned complete stays surfaced. A spawned hull finishes on the frame it is created, a built one later.
// The start layer has no say in it: MOV-011 v4 starts every submarine surfaced.
inline bool DiveWhenBuilt(bool diveOnCompletion, bool submerged, int createdFrame, int finishedFrame) {
	return diveOnCompletion && !submerged && finishedFrame > createdFrame;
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
