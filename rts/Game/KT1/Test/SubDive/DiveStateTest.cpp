/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/DiveState.h, engine-free (recheck 03-071/081/084).

#include "../KT1Test.h"

#include <cmath>
#include <initializer_list>

#include "Game/KT1/Core/SubDive/DiveState.h"
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"

using namespace KT1::Core::SubDive;

namespace {
	bool Near(float a, float b) { return std::fabs(a - b) <= 0.001f; }
	constexpr float CLEAR = 0.26f;   // PARITY: the 0.25 floor clearance of the original, as our default (DESIGN rounding)
}

KT1_CASE("DIVE-DECK-GUN", "N40: a deck gun is off when down and until its doors have opened after surfacing; going down from the surface it stays on") {
	KT1_CHECK(DeckGunShut(true, false, 0, 0, 30));        // starts submerged, never moved
	KT1_CHECK(DeckGunShut(false, true, 60, 120, 30));     // coming up
	KT1_CHECK(DeckGunShut(false, true, 120, 120, 30) && DeckGunShut(false, true, 149, 120, 30));   // up, opening
	KT1_CHECK(!DeckGunShut(false, true, 150, 120, 30));   // open
	KT1_CHECK(!DeckGunShut(true, false, 60, 120, 30));    // going down from the surface
	KT1_CHECK(DeckGunShut(true, false, 120, 120, 30));    // down
	KT1_CHECK(DeckGunShut(true, true, 10, 60, 30));       // turned back down before it was up
	KT1_CHECK(!DeckGunShut(false, false, 10, 60, 30));    // turned back up before it was down
}

KT1_CASE("SUBDIVE-TOGGLE-WHEN-BUILT", "MOV-011 v5: a hull with the completion order takes it when a builder finishes it, not when it is spawned") {
	KT1_CHECK(TogglesWhenBuilt(true, 100, 900));
	KT1_CHECK(!TogglesWhenBuilt(true, 100, 100));    // spawned complete
	KT1_CHECK(!TogglesWhenBuilt(false, 100, 900));   // every other submarine keeps its start layer
}

KT1_CASE("SUBDIVE-FIRST-STEP", "MOV-011 v5: a hull that starts submerged is at its full depth from its first step, with no dive") {
	// DESIGN test values: depth 5.2, sea floor at -40 and at -3
	for (const int elapsed : {0, 1, 2, 900}) {   // created, the next steps, out of the factory
		KT1_CHECK(!Timing(elapsed, 0.0f).changing);
		const float depth = DepthNow(5.2f, 5.2f, elapsed, 0.0f);
		KT1_CHECK_EQ(depth, 5.2f);
		KT1_CHECK(Near(TargetHeight(-40.0f, -depth, CLEAR, 0.0f), -5.2f));
		KT1_CHECK(Near(TargetHeight(-3.0f, -depth, CLEAR, 0.0f), -2.74f));   // shallow: the floor holds it up
	}
	// the destroyer's completion order: from full depth to the surface over the whole time
	KT1_CHECK(Near(DepthNow(5.2f, 0.0f, 0, 60.0f), 5.2f));
	const float half = DepthNow(5.2f, 0.0f, 30, 60.0f);
	KT1_CHECK(half > 0.0f && half < 5.2f);
	KT1_CHECK_EQ(DepthNow(5.2f, 0.0f, 60, 60.0f), 0.0f);
}

KT1_CASE("SUBDIVE-FINAL-STEP", "03-071/084 idle units still apply the final pose on the frame their layer changes") {
	// Surfacing from 1.75 of a 3-unit dive takes 17.5 of 30 frames.
	for (const float duration : {17.5f, 18.0f}) {
		const auto before = Timing(17, duration);
		KT1_CHECK(before.changing && before.needsUpdate);
		const auto end = Timing(18, duration);
		KT1_CHECK(!end.changing && end.needsUpdate);
		const auto after = Timing(19, duration);
		KT1_CHECK(!after.changing && !after.needsUpdate);
	}
	KT1_CHECK(Timing(1, 0.25f).needsUpdate && !Timing(1, 0.25f).changing);
	KT1_CHECK(!Timing(0, 0.0f).needsUpdate);
}

KT1_CASE("SUBDIVE-AVAIL", "the depth a dive can reach is the water above floor + clearance, never below 0") {
	KT1_CHECK(Near(AvailableDepth(-10.0f, CLEAR), 9.74f));
	KT1_CHECK(Near(AvailableDepth(-0.1f, CLEAR), 0.0f));
	KT1_CHECK(Near(AvailableDepth(5.0f, CLEAR), 0.0f));
}

KT1_CASE("SUBDIVE-SHALLOW-END", "a dive over a shallow floor ends once the depth reaches the floor's limit; a deep floor waits for the target") {
	// target 5 elmos (DESIGN: test value), floor at -3: the limit is 2.74
	KT1_CHECK(!FloorEndsDive(true, 1.0f, 5.0f, -3.0f, CLEAR));
	KT1_CHECK(FloorEndsDive(true, 2.74f, 5.0f, -3.0f, CLEAR));
	KT1_CHECK(FloorEndsDive(true, 3.5f, 5.0f, -3.0f, CLEAR));
	// floor at -20: deeper than the target, never ended early
	KT1_CHECK(!FloorEndsDive(true, 4.9f, 5.0f, -20.0f, CLEAR));
}

KT1_CASE("SUBDIVE-SURFACE-NOT-ENDED", "surfacing is never ended by the floor; a zero target is never ended early") {
	KT1_CHECK(!FloorEndsDive(false, 2.0f, 0.0f, -1.0f, CLEAR));
	KT1_CHECK(!FloorEndsDive(true, 0.0f, 0.0f, -1.0f, CLEAR));
}

KT1_CASE("SUBDIVE-SINE-CURVE", "audit-dive-surface: the original's sine-speed dive, same ends, monotone, symmetric") {
	for (const float d : {1.5f, 2.0f, 3.0f}) {
		KT1_CHECK(Near(SineFraction(0.0f, d), 0.0f));
		KT1_CHECK(Near(SineFraction(1.0f, d), 1.0f));
		float last = 0.0f;
		for (int i = 1; i <= 100; ++i) {
			const float f = SineFraction(i / 100.0f, d);
			KT1_CHECK(f >= last - 0.0001f);
			last = f;
		}
		KT1_CHECK(std::fabs(SineFraction(0.5f, d) - 0.5f) <= 0.08f);   // the middle of the time is near the middle of the depth
		KT1_CHECK(SineFraction(0.1f, d) < 0.1f);                      // slow at the start
		KT1_CHECK(SineFraction(0.9f, d) > 0.9f);                      // slow at the end
	}
	KT1_CHECK(Near(SineFraction(0.5f, 0.0f), 1.0f));                  // no move: already there
}

KT1_CASE("SUBDIVE-WATER-PARTS", "a dived ship and a surface ship are not in each other's way, whatever the length of the hull") {
	const WaterPart ship = PartOf(false, false, false), walker = PartOf(false, false, true);
	const WaterPart down = PartOf(true, true, false), up = PartOf(true, false, false);
	KT1_CHECK(down != ship && down != up);          // the long hull's back is near the surface: no matter
	KT1_CHECK(up == ship);                          // a surfaced submarine meets ships
	KT1_CHECK(down == PartOf(true, true, true));    // two dived ones meet, long or short
	KT1_CHECK(down != walker && ship != walker);    // one on the floor meets neither
	KT1_CHECK(PartOf(true, false, true) == ship);   // a low hull that is up is up
}

KT1_CASE("SUBDIVE-PART-FRAME", "the layer counts for the others from the end of the dive, and never changes within a step") {
	const int from = PartFrame(100, 45.5f);
	KT1_CHECK(from == 146);
	KT1_CHECK(Timing(145 - 100, 45.5f).changing && !Timing(from - 100, 45.5f).changing);   // the same frame as the layer's own
	KT1_CHECK(!DownFor(145, from, true, false) && DownFor(146, from, true, false));         // down
	KT1_CHECK(DownFor(145, from, false, true) && !DownFor(146, from, false, true));         // up
	// a shallow floor ends the dive within the step of frame 120: before and after that write the others find the same
	KT1_CHECK(DownFor(120, from, true, false) == DownFor(120, PartFrameFloor(120), true, false));
	KT1_CHECK(DownFor(121, PartFrameFloor(120), true, false));
	KT1_CHECK(DownFor(7, 0, true, false) && !DownFor(7, 0, false, false));                  // never dived: as it was made
}
