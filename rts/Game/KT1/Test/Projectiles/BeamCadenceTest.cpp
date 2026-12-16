/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 beam collision cadence cases (07-004, CMB-013 v1): the delay conversion and the counter rules, worked by hand.

#include "Game/KT1/Core/Projectiles/BeamCadence.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
} // namespace

KT1_RATE_CASE("PRJ-BEAMCADENCE-STEPS", "07-004: a delay in seconds becomes a step interval (period-1) at this rate") {
	const int sps = testCase.StepsPerSecond();
	KT1_CHECK_EQ(BeamIntervalSteps(0.0f), sps == 30 ? 2 : 0);
	KT1_CHECK_EQ(BeamIntervalSteps(0.052f), sps == 30 ? 2 : 0);
	KT1_CHECK_EQ(BeamIntervalSteps(0.104f), sps == 30 ? 5 : 1);
	KT1_CHECK_EQ(BeamIntervalSteps(0.21f), sps == 30 ? 8 : 2);
}

KT1_RATE_CASE("PRJ-BEAMCADENCE-HUD", "06-092: HUD counts the same pulse events as the live timer") {
	for (const float active : {0.01f, 0.2f, 0.4f, 0.7f, 1.1f}) {
		BeamCadence c;
		c.intervalSteps = BeamIntervalSteps(0.1f);
		c.Enable();
		const int frames = std::max(1, static_cast<int>(active * testCase.StepsPerSecond()));
		int seen = 0;
		for (int step = 0; step < frames; ++step) seen += c.Tick() ? 1 : 0;
		KT1_CHECK_EQ(DisplayPulses(active, 0.1f), seen);
	}
}

KT1_CASE("PRJ-BEAMCADENCE-TICK", "07-004: Enable primes the counter (due at once, then every interval+1); Disable holds it") {
	BeamCadence c;
	c.intervalSteps = 5;
	c.Enable();

	bool dues[18] = {};
	for (int t = 0; t < 18; ++t)
		dues[t] = c.Tick();
	KT1_CHECK(dues[0] && dues[6] && dues[12]);
	KT1_CHECK(!dues[1] && !dues[5] && !dues[7] && !dues[11] && !dues[13] && !dues[17]);

	// disable mid-count: no dues, and the counter is left where it stands; re-enable primes it again
	BeamCadence d;
	d.intervalSteps = 5;
	d.Enable();
	KT1_CHECK(d.Tick());          // due at once, counter reset
	KT1_CHECK(!d.Tick());         // counting again
	KT1_CHECK(!d.Tick());
	const int32_t held = d.counter;
	d.Disable();
	KT1_CHECK_EQ(d.counter, held);
	KT1_CHECK(!d.Tick());
	KT1_CHECK(!d.Tick());
	KT1_CHECK(!d.Tick());
	KT1_CHECK_EQ(d.counter, held);
	d.Enable();
	KT1_CHECK(d.Tick());          // due the very next tick

	// interval 0 checks every tick; a fresh cadence never checks until enabled
	BeamCadence e;
	e.intervalSteps = 0;
	KT1_CHECK(!e.Tick());
	e.Enable();
	KT1_CHECK(e.Tick() && e.Tick() && e.Tick());
}

KT1_CASE("PRJ-BEAMCADENCE-EVENT", "07-004: a landing on the target is a Hit; else a non-unit stop is Irrelevant, else a Miss") {
	KT1_CHECK(BeamEventOf(true, true) == BeamEvent::Hit);
	KT1_CHECK(BeamEventOf(true, false) == BeamEvent::Hit);
	KT1_CHECK(BeamEventOf(false, true) == BeamEvent::Irrelevant);
	KT1_CHECK(BeamEventOf(false, false) == BeamEvent::Miss);
}
