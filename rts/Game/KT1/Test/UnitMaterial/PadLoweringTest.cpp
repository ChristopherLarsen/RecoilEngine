/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// L019: the Hadean product's drawn way down to its pad.
#include <cmath>

#include "../KT1Test.h"
#include "Game/KT1/Core/UnitMaterial/PadLowering.h"

using namespace KT1::Core::UnitMaterial;

KT1_CASE("UNITMAT-PAD-LIFT", "a product starts its height above the pad, only ever comes down and ends on it") {
	for (const float seconds : {2.0f, 10.0f, 60.0f}) {
		KT1_CHECK(PadLift(0.0f, 16.0f, seconds) == 16.0f);
		KT1_CHECK(PadLift(1.0f, 16.0f, seconds) == 0.0f);
		float last = 16.0f;
		for (int i = 1; i < 100; ++i) {
			const float lift = PadLift(i * 0.01f, 16.0f, seconds);
			KT1_CHECK(lift <= last && lift >= (1.0f - i * 0.01f) * 16.0f - 1e-3f);   // never ahead of the build
			last = lift;
		}
	}
	KT1_CHECK(std::fabs(PadLift(0.5f, 16.0f, 10.0f) - 14.75f) < 1e-3f);   // slow at first: 2 x 10 x 0.0625 fallen
	KT1_CHECK(std::fabs(PadLift(0.9f, 16.0f, 60.0f) - 1.6f) < 1e-3f);     // level with the build
	KT1_CHECK(PadLift(0.5f, 0.0f, 10.0f) == 0.0f);
}

KT1_CASE("UNITMAT-PAD-LIFT-SAMPLES", "steps in a row join up; the first sight and a gap do not slide; the last step lands") {
	LiftRow row;
	auto s = row.Next(100, 12.0f);
	KT1_CHECK(s.prev == 12.0f && s.now == 12.0f);
	s = row.Next(101, 11.0f);
	KT1_CHECK(s.prev == 12.0f && s.now == 11.0f);
	s = row.Next(150, 5.0f);
	KT1_CHECK(s.prev == 5.0f && s.now == 5.0f);
	s = row.Next(151, 0.0f);
	KT1_CHECK(s.prev == 5.0f && s.now == 0.0f);
}
