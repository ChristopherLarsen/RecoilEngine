/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/UnitAnim/SonarPulse.h, engine-free: 12-053 a working sonar pulses once per period, spread by unit id, and is silent when off.

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitAnim/SonarPulse.h"

using namespace KT1::Core::SonarPulse;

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
