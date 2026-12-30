/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/DrawHost/Pan.h"
#include <limits>
#include "Game/KT1/Core/DrawHost/LocalLead.h"

KT1_CASE("ASYNCVIEW-LEAD", "allow the current step and one lookahead without replaying debt") {
	using KT1::Core::DrawHost::LimitLocalLead;
	for (unsigned n=0; n<64; ++n) {
		KT1_CHECK(LimitLocalLead(n, 100, -1) == n);
		KT1_CHECK(LimitLocalLead(n, 99, 100) == n);
		for (int lag=0; lag<64; ++lag) {
			const unsigned admit = LimitLocalLead(n, 100+lag, 100);
			KT1_CHECK(admit == std::min(n, unsigned(std::max(0, 2-lag))));
		}
	}
}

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

KT1_CASE("ASYNCVIEW-PREFERENCE", "per-client presentation, opt out, diagnostic overrides and replay guard") {
	using KT1::Core::DrawHost::Presentation;
	KT1_CHECK(Presentation(0,true,false)==8);
	KT1_CHECK(Presentation(0,false,false)==0);
	for (int probe=0; probe<=9; ++probe) {
		for (bool on: {false,true}) {
			KT1_CHECK(Presentation(probe,on,true)==(probe==1 ? 1 : 0));
			if (probe) KT1_CHECK(Presentation(probe,on,false)==probe);
		}
	}
}

KT1_CASE("ASYNCVIEW-YIELD", "only the solo speed 2 host with an active geometry worker") {
	using KT1::Core::DrawHost::YieldForDraw;
	for (int mode=1; mode<=3; ++mode) {
		for (int flags=0; flags<256; ++flags) {
			const bool hold = YieldForDraw(mode, 1+(flags&1), 1+((flags>>1)&1), !(flags&4),
				flags&8, flags&16, flags&32, flags&64, !(flags&128));
			KT1_CHECK(hold == (mode == 2 && flags == 0));
		}
	}
}

KT1_CASE("ASYNCVIEW-STEPS", "steps before a picture: the setting, in any live match with a scene to draw again, unless the client is far behind") {
	using KT1::Core::DrawHost::StepsBeforePicture;
	for (int rate: {10, 30}) {
		for (int wanted=0; wanted<=3; ++wanted) {
			for (int behind: {0, 1, rate, 2*rate, 2*rate+1, 20*rate}) {
				for (int flags=0; flags<16; ++flags) {
					const int steps = StepsBeforePicture(wanted, behind, rate, flags&1, flags&2, flags&4, !(flags&8));
					KT1_CHECK(steps == (flags == 0 && behind <= 2*rate ? wanted : 0));
				}
			}
		}
	}
}

KT1_CASE("ASYNCVIEW-POSE-STEPS", "a picture after several steps is smooth only within the allowed number") {
	for (int allowed=0; allowed<=3; ++allowed) {
		for (int ran=0; ran<=5; ++ran) {
			KT1::Core::DrawHost::PoseClock clock;
			clock.Next(700, 40, true, allowed);
			clock.Next(700+ran, 80, true, allowed);
			KT1_CHECK(clock.smooth == (ran >= 1 && ran <= std::max(1, allowed)));
			KT1_CHECK(clock.Sample(0) == (clock.smooth ? 0.f : 1.f));
		}
	}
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

KT1_CASE("ASYNCVIEW-NEED", "the copies rest only after a calm stretch and return with the first long step") {
	using KT1::Core::DrawHost::StepNeed;
	StepNeed need;
	for (int i=0; i<StepNeed::CALM; ++i) {
		KT1_CHECK(need.Needed());
		need.Ended(3);
	}
	KT1_CHECK(!need.Needed());
	need.Ended(StepNeed::LONG_MS);
	KT1_CHECK(need.Needed());
	// one long step in every stretch keeps them
	for (int i=0; i<10*StepNeed::CALM; ++i) {
		need.Ended(i % (StepNeed::CALM-1) == 0 ? 12.f : 1.f);
		KT1_CHECK(need.Needed());
	}
}
