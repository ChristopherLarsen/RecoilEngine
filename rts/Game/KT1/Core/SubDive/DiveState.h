/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a submarine's dive ends early on a shallow floor (03-071/081/084), engine-free and tested in
// Test/SubDive/DiveStateTest.cpp. The water above floor + clearance is the most a dive can reach. A dive whose
// target is deeper than that ends once the current depth reaches it: the unit then counts as dived (the "sub"
// layer) and holds that depth, instead of waiting out the full dive time at the floor.

#ifndef KT1_CORE_SUBDIVE_DIVE_STATE_H
#define KT1_CORE_SUBDIVE_DIVE_STATE_H

#include <cmath>

#include "Game/KT1/Core/Common/SyncMath.h"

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
		s = std::fmin(depthMu, s + std::fmax(0.01f, 0.1f * SyncMath::Sin(ph * PI)));
	}
	if (n <= 0) return 1.0f;
	const float at = u * static_cast<float>(n);
	const int whole = static_cast<int>(at);
	float s = 0.0f, prev = 0.0f;
	for (int i = 0; i <= whole && i < n; ++i) {
		prev = s;
		float ph = s / depthMu; if (ph > 0.5f) ph = 1.0f - ph;
		s = std::fmin(depthMu, s + std::fmax(0.01f, 0.1f * SyncMath::Sin(ph * PI)));
	}
	const float frac = at - static_cast<float>(whole);
	return (prev + (s - prev) * frac) / depthMu;
}

// PARITY (MOV-011 v5): the original gives a hull its layer when it is created, from its definition alone: being built or
// spawned makes no difference (supcom_start_submerged). The Seraphim destroyer and mobile sonar (supcom_dive_on_completion)
// then take one dive order when a builder finishes them, and that order is a toggle: the destroyer, down from its
// creation, comes up; the sonar, which starts up, goes down. A hull spawned complete finishes on the frame it is created
// and takes no such order.
inline bool TogglesWhenBuilt(bool toggleOnCompletion, int createdFrame, int finishedFrame) {
	return toggleOnCompletion && finishedFrame > createdFrame;
}

// 03-085/121: Down starts the restrictions and Top releases them. Layer queries alone
// cannot distinguish a descending hull from one that is still at the surface.
inline bool BelowSurface(bool ordered, bool changing) {
	return ordered || changing;
}

// Who is in whose way goes by the layer, not by how deep the model reaches: a long hull at full depth still has its back near the surface.
// Two movers in different parts of the water neither meet, block nor give way. PARITY: faf-re ai/CAiSteeringImpl.cpp:854-868, one test for
// steering, collisions and blocked squares
enum class WaterPart { Top, Sub, Floor };

constexpr WaterPart PartOf(bool dives, bool down, bool underWater) {
	if (dives) return down ? WaterPart::Sub : WaterPart::Top;
	return underWater ? WaterPart::Floor : WaterPart::Top;
}

// The frame from which an ordered dive or rise counts for the others: its end. A shallow floor can end a dive within a hull's own step,
// while other threads look at it: that end counts from the next frame, so that every look in this one finds the same.
inline int PartFrame(int start, float duration) { return start + static_cast<int>(std::ceil(std::fmax(0.0f, duration))); }
constexpr int PartFrameFloor(int now) { return now + 1; }
constexpr bool DownFor(int frame, int from, bool ordered, bool wasDown) { return frame >= from ? ordered : wasDown; }

// N40: a submarine's deck gun behind doors. It is off while the hull is in the submerged layer, and after surfacing until its opening
// clip has ended; a hull on its way down from the surface keeps it until it is down. `leftSub`: the last move left from the submerged
// layer, also after a turn back part-way. elapsed, moveFrames: of the last move; a hull that never moved has 0 for its length.
// PARITY: units/XSS0203/XSS0203_script.lua:29-62, units/XSS0304/XSS0304_script.lua:30-63 (on the layer's change, not the order's)
inline bool DeckGunShut(bool ordered, bool leftSub, int elapsed, float moveFrames, float openFrames) {
	const float since = static_cast<float>(elapsed) - moveFrames;   // the move's end
	return ordered ? (leftSub || since >= 0.0f) : (leftSub && since < openFrames);
}

// MOV-011 R4: the layer changes on the first frame at the destination depth. Run the height update
// on that frame too, even if surfacing from shallow water took a fractional number of frames.
struct DiveTiming { bool changing; bool needsUpdate; };

inline DiveTiming Timing(int elapsed, float duration) {
	if (duration <= 0.0f) return {false, false};
	return {static_cast<float>(elapsed) < duration, static_cast<float>(elapsed - 1) < duration};
}

// The ordered depth now, elmos (positive down): along the curve during a move, else the end depth. A hull that starts
// submerged has no move (duration 0), so it is at its full depth from its first step (MOV-011 v5).
// PARITY (audit-dive-surface): the original's sine-speed profile over the same total time (8 elmos a map unit)
inline float DepthNow(float from, float to, int elapsed, float duration) {
	if (!Timing(elapsed, duration).changing) return to;
	const float u = std::fmax(0.0f, std::fmin(1.0f, elapsed / duration));
	return from + (to - from) * SineFraction(u, std::fabs(to - from) / 8.0f);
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
