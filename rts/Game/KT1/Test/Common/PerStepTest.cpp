/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core cases: values a step that were set at 30 steps a second, at both rates (SIM-10HZ, the places RR-27's sweep missed).

#include <cmath>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Test/KT1Test.h"

namespace PerStep = KT1::Core::PerStep;

KT1_CASE("COMMON-PER-STEP-30", "at 30 steps a second nothing changes, to the last bit") {
	for (const float v : {0.0f, 0.0001f, 0.01f, 0.05f, 0.95f, 3.3f})
		KT1_CHECK(PerStep::Speed(v, 30) == v && PerStep::SpeedSq(v, 30) == v && PerStep::Keep(v, 30) == v);
	for (const int32_t n : {-1, 0, 1, 16, 20, 256}) KT1_CHECK_EQ(PerStep::Budget(n, 30), n);
}

KT1_RATE_CASE("COMMON-PER-STEP", "a speed limit, a load and a decay are the same a second at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	const auto near = [](float a, float b) { return std::fabs(a - b) < 0.0001f; };
	KT1_CHECK(near(PerStep::Speed(0.01f, sps) * sps, 0.3f));
	KT1_CHECK(near(std::sqrt(PerStep::SpeedSq(0.0001f, sps)) * sps, 0.3f));
	KT1_CHECK_EQ(PerStep::Budget(16, sps) * sps, 480);
	KT1_CHECK_EQ(PerStep::Budget(0, sps), 0);   // no limit, or nothing at all: never lifted or made up
	float left = 1;
	for (int32_t i = 0; i < sps; ++i) left *= PerStep::Keep(0.95f, sps);
	KT1_CHECK(near(left, 0.2146388f));   // 0.95 to the 30th
}
