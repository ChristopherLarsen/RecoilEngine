/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/UnitAnim/SonarPulse.h, engine-free: 12-053 a working sonar pulses once per period, spread by unit id, and is silent when off.

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitAnim/SonarPulse.h"

using namespace KT1::Core::SonarPulse;

static bool Near(float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; }

KT1_CASE("SONAR-PULSE-STEPS", "12-053 the pulse period follows the sim rate; the sound and the ring use one Due") {
	KT1_CHECK_EQ(PeriodSteps(30), PERIOD_FRAMES);
	KT1_CHECK_EQ(PeriodSteps(10), PERIOD_FRAMES / 3);
	KT1_CHECK_EQ(PeriodSteps(0), PERIOD_FRAMES);
	int n = 0;
	for (int f = 0; f < PeriodSteps(10) * 3; ++f) n += Due(f, 9, true, PeriodSteps(10));
	KT1_CHECK_EQ(n, 3);
}

KT1_CASE("SONAR-RING", "12-053 the ring grows from its start to the largest radius and fades out") {
	KT1_CHECK(Near(RingAge(0.8f, 1.6f), 0.5f));
	KT1_CHECK(Near(RingAge(1.0f, 0.0f), 1.0f));
	KT1_CHECK(Near(RingRadius(100.0f, 0.0f), 100.0f * RING_START));
	KT1_CHECK(Near(RingRadius(100.0f, 1.0f), 100.0f));
	KT1_CHECK(Near(RingRadius(100.0f, 2.0f), 100.0f));                 // past its life it stays at the largest
	KT1_CHECK(Near(RingRadius(100.0f, -1.0f), 100.0f * RING_START));   // before its birth it stays at the start
	KT1_CHECK(RingRadius(100.0f, 0.3f) < RingRadius(100.0f, 0.6f));
	KT1_CHECK(Near(RingAmount(0.0f), 1.0f));
	KT1_CHECK(Near(RingAmount(0.25f), 0.75f));
	KT1_CHECK(Near(RingAmount(1.0f), 0.0f));
	KT1_CHECK(Near(RingAmount(-0.5f), 0.0f));
}

KT1_CASE("SONAR-PULSE", "12-053 one pulse per period per working sonar, phase by unit id, none when it does not work") {
	int a = 0, b = 0, off = 0, same = 0;
	for (int f = 0; f < PERIOD_FRAMES * 4; ++f) {
		a += Due(f, 5, true);
		b += Due(f, 6, true);
		off += Due(f, 5, false);
		same += Due(f, 5, true) && Due(f, 6, true);
	}
	KT1_CHECK_EQ(a, 4);
	KT1_CHECK_EQ(b, 4);
	KT1_CHECK_EQ(off, 0);
	KT1_CHECK_EQ(same, 0);                    // two neighbours never pulse on one frame
	KT1_CHECK(!Due(-1, 5, true));
	KT1_CHECK(!Due(10, 5, true, 0));          // a zero period never pulses
}
