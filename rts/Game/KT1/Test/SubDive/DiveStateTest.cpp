/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/DiveState.h, engine-free (recheck 03-071/081/084).

#include "../KT1Test.h"

#include <cmath>
#include <initializer_list>

#include "Game/KT1/Core/SubDive/DiveState.h"

using namespace KT1::Core::SubDive;

namespace {
	bool Near(float a, float b) { return std::fabs(a - b) <= 0.001f; }
	constexpr float CLEAR = 0.26f;   // PARITY: the 0.25 floor clearance of the original, as our default (DESIGN rounding)
}

KT1_CASE("SUBDIVE-COMPLETION", "only a deferred hull under construction waits for a completion order") {
	KT1_CHECK(!StartSubmerged(true, true, true));
	KT1_CHECK(StartSubmerged(true, false, true));
	KT1_CHECK(StartSubmerged(true, true, false));
	KT1_CHECK(!StartSubmerged(false, false, true));
}

KT1_CASE("SUBDIVE-DIVE-WHEN-BUILT", "PARITY: a hull with the dive-on-completion flag dives when a builder finishes it, not when it is spawned") {
	KT1_CHECK(DiveWhenBuilt(true, false, 100, 900));
	KT1_CHECK(!DiveWhenBuilt(true, false, 100, 100));   // spawned complete
	KT1_CHECK(!DiveWhenBuilt(true, true, 100, 900));    // already ordered down
	KT1_CHECK(!DiveWhenBuilt(false, false, 100, 900));  // every other submarine stays up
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
