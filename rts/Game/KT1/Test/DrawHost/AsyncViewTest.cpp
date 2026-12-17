/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/Pan.h"
#include <limits>

KT1_CASE("ASYNCVIEW-PAN", "presentation evaluates only the requested camera transition, without extrapolation") {
	using KT1::Core::DrawHost::PanFraction;
	bool valid = true;
	for (float exponent: {0.5f, 1.0f, 2.0f, 4.0f}) {
		for (int left = 1; left <= 1024; ++left) {
			const float residual = std::pow(left / 1024.f, exponent);
			float last = 0;
			for (int age = 0; age <= 1100; age += 11) {
				const float t = PanFraction(float(age), float(left), exponent);
				const float expected = std::pow(std::max(0, left - age) / 1024.f, exponent);
				valid &= t >= last && t <= 1.f && std::abs(residual*(1-t)-expected) < 0.000001f;
				last = t;
			}
		}
	}
	KT1_CHECK(valid);
	KT1_CHECK(PanFraction(20, 0, 1) == 0 && PanFraction(20, 10, 1) == 1);
	KT1_CHECK(PanFraction(20, 10, std::numeric_limits<float>::quiet_NaN()) == 0);
}

KT1_CASE("ASYNCVIEW-POSE", "completed steps only, no extrapolation or cross-pause interpolation") {
	KT1::Core::DrawHost::PoseClock clock;
	clock.Next(700, 50, true);
	KT1_CHECK(clock.Sample(0) == 1);
	for (int i=701; i<1200; ++i) {
		clock.Next(i, float(33 + i % 60), true);
		KT1_CHECK(clock.Sample(0) == 0 && clock.Sample(200) == 1);
		for (int t=0; t<150; ++t) KT1_CHECK(clock.Sample(float(t)) <= clock.Sample(float(t+1)));
	}
	clock.Next(1200, 40, false);
	KT1_CHECK(clock.Sample(1) == 1);
	clock.Next(1202, 35, true);
	KT1_CHECK(clock.Sample(1) == 1);
	clock.Next(1203, 200, true);
	KT1_CHECK(clock.Sample(1) == 1);
	clock.Next(1204, std::numeric_limits<float>::quiet_NaN(), true);
	KT1_CHECK(clock.Sample(1) == 1);
}
