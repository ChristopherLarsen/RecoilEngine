/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Common/PerStep.h and Rate::Of30 as the stock units, orders and features use them (Sim/Units, Sim/Features): the same
// times, distances and shares at 30 and at 10 steps a second (SIM-10HZ-PLAN step 1c). At 30 every value must be the stock
// number itself, bit for bit.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Common/Rate.h"

#include <cmath>

using namespace KT1::Core;
namespace F = KT1::Core::PerStep;

// the numbers at their places
static int32_t ExitClearEvery(int32_t sps) { return Rate::Of30(8, sps); }          // Factory.cpp
static int32_t YardShutsAfter(int32_t sps) { return 7 * sps; }
static float DamageKept(int32_t sps) { return F::Keep(0.9f, sps); }                // Unit.cpp
static float ErrorDrift(int32_t sps) { return F::Speed(1.0f / 256.0f, sps); }
static constexpr int32_t ERROR_SLOW_UPDATES = 15;
static float StandingSq(int32_t sps) { return F::SpeedSq(0.01f, sps); }            // MobileCAI.cpp, BuilderCAI.cpp
// UnitScript.cpp, DoSpin: true when the piece has come to rest
static bool SpinSpeed(float& speed, float dest, float accel, int32_t sps) { return F::Toward(speed, dest, accel, sps) && speed == 0.0f; }

static bool Close(float a, float b, float within) { return std::fabs(a - b) <= within; }

KT1_CASE("FRAMES30-IDENTITY", "at 30 steps a second every number is the stock one, bit for bit") {
	KT1_CHECK_EQ(F::InStep(30), 1);
	KT1_CHECK_EQ(F::FrameOf(1234, 0, 30), 1234);
	KT1_CHECK_EQ(ExitClearEvery(30), 8);
	KT1_CHECK_EQ(YardShutsAfter(30), 210);
	KT1_CHECK_EQ(DamageKept(30), 0.9f);
	KT1_CHECK_EQ(ErrorDrift(30), 1.0f / 256.0f);
	KT1_CHECK_EQ(ERROR_SLOW_UPDATES, 15);
	KT1_CHECK_EQ(StandingSq(30), 0.01f);
	for (const float v: {8.0f, 10.0f, 20.0f, 80.0f, 0.4f, 0.01f, 0.1f}) {
		KT1_CHECK_EQ(F::Ahead(v, 30), v);
		KT1_CHECK_EQ(F::Speed(v, 30), v);
	}
}

// C37: the stock test was (frame & 7) == 0
KT1_RATE_CASE("FRAMES30-FACTORY", "a factory clears its exit about 4 times a second and shuts an idle yard after 7 s") {
	const int sps = testCase.StepsPerSecond();
	int asks = 0;
	bool stock = true;
	for (int step = 0; step < 60 * sps; ++step) {
		const bool ask = step % ExitClearEvery(sps) == 0;
		asks += ask;
		stock = stock && (sps != 30 || ask == ((step & 7) == 0));
	}
	KT1_CHECK(stock);
	KT1_CHECK(asks >= 200 && asks <= 225);   // 225 a minute at 30, 200 at 10
	KT1_CHECK_EQ(Rate::Seconds(YardShutsAfter(sps)), 7.0f);
}

KT1_RATE_CASE("FRAMES30-SPIN", "a spinning piece gains and loses speed at the same pace a second") {
	const int sps = testCase.StepsPerSecond();
	const float accel = 0.01f;   // rad/s a frame of 30: 0.3 rad/s a second
	float speed = 0;
	for (int step = 0; step < 2 * sps; ++step)
		KT1_CHECK(!SpinSpeed(speed, 3.0f, accel, sps));
	KT1_CHECK(Close(speed, 0.6f, 0.001f));
	int steps = 0;
	while (!SpinSpeed(speed, 0.0f, accel, sps) && steps < 10 * sps) ++steps;
	KT1_CHECK_EQ(speed, 0.0f);
	KT1_CHECK(Close(Rate::Seconds(steps), 2.0f, 0.11f));
	// never past the speed asked for, either way round
	KT1_CHECK(!SpinSpeed(speed, -0.001f, accel, sps));
	KT1_CHECK_EQ(speed, -0.001f);
}

KT1_RATE_CASE("FRAMES30-DAMAGE", "recent damage fades by the same share a second") {
	const int sps = testCase.StepsPerSecond();
	float damage = 1000;
	for (int step = 0; step < sps / 2; ++step) damage *= DamageKept(sps);
	KT1_CHECK(Close(damage, 1000.0f * std::pow(0.9f, 15.0f), 0.05f));
}

// Unit::UpdatePosErrorParams: slow updates come every half second at any rate
KT1_RATE_CASE("FRAMES30-RADAR", "a blip's error drifts 225/256 of the way in 7.5 s, then a new one is picked") {
	const int sps = testCase.StepsPerSecond();
	float error = 0, drift = ErrorDrift(sps);
	int left = ERROR_SLOW_UPDATES, step = 0;
	for (; left > 0; ++step) {
		error += drift;
		if (step % (sps / 2) == sps / 2 - 1) --left;
	}
	KT1_CHECK_EQ(Rate::Seconds(step), 7.5f);
	KT1_CHECK(Close(error, 225.0f / 256.0f, 0.0001f));
}

KT1_RATE_CASE("FRAMES30-AHEAD", "a look ahead along the travel ends at the same place") {
	const int sps = testCase.StepsPerSecond();
	const float perSecond = 90;   // elmos
	for (const float frames: {8.0f, 10.0f, 20.0f, 80.0f})
		KT1_CHECK(Close(perSecond / sps * F::Ahead(frames, sps), perSecond * frames / 30.0f, 0.001f));
}

KT1_RATE_CASE("FRAMES30-STANDING", "slower than 3 elmos a second counts as standing") {
	const int sps = testCase.StepsPerSecond();
	const auto stands = [sps](float perSecond) { return (perSecond / sps) * (perSecond / sps) < StandingSq(sps); };
	KT1_CHECK(stands(2.9f));
	KT1_CHECK(!stands(3.1f));
}

// Feature::Update and EmitGeoSmoke walk the frames a step stands for
KT1_RATE_CASE("FRAMES30-PUFFS", "wrecks and vents give as many puffs a second, each as long and as far") {
	const int sps = testCase.StepsPerSecond();
	for (int id = 0; id < 4; ++id) {
		int wreck = 0, vent = 0, last = -1;
		bool everyFrameOnce = true;
		for (int step = 0; step < 4 * sps; ++step) {
			for (int i = 0; i < F::InStep(sps); ++i) {
				const int frame = F::FrameOf(step, i, sps);
				everyFrameOnce = everyFrameOnce && frame == last + 1;
				last = frame;
				wreck += ((frame + id) & 3) == 0;
				++vent;
			}
		}
		KT1_CHECK(everyFrameOnce);
		KT1_CHECK_EQ(wreck, 30);
		KT1_CHECK_EQ(vent, 120);
	}
	// 50 frames of life at 2 elmos a frame
	KT1_CHECK(Close(Rate::Seconds(Rate::Of30(50, sps)), 50.0f / 30.0f, 0.05f));
	KT1_CHECK(Close(Rate::Of30(50, sps) * F::Speed(2.0f, sps), 100.0f, 3.0f));
}

// the counts that go through Rate::Of30 at their place, in seconds; a step at 10 is 0.1 s, so within half of one
KT1_RATE_CASE("FRAMES30-WAITS", "the stock waits last as long") {
	const int sps = testCase.StepsPerSecond();
	// 3 quad place and avoidance, 5 vent look, 10 idle look, 15 and 30 seismic ping, 32 free ids, 40 guard answer, 60 air guard order,
	// 300 wreck smoke, 600 idle healing
	for (const int frames: {3, 5, 10, 15, 30, 32, 40, 60, 300, 600}) {
		KT1_CHECK(Close(Rate::Seconds(Rate::Of30(frames, sps)), frames / 30.0f, 0.0501f));
		KT1_CHECK(sps != 30 || Rate::Of30(frames, sps) == frames);
	}
	KT1_CHECK_EQ(Rate::Seconds(Rate::Of30(3, sps)), 0.1f);
}
