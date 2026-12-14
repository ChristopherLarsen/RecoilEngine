/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelReasons.h, engine-free: 12-055 stun and the other reasons switch off radar, sonar and omni, not vision.

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/IntelReasons.h"

using namespace KT1::Core::IntelReasons;

KT1_CASE("INTEL-WHY", "12-055 a stunned unit loses its switched sensors, keeps its vision, and returns when every reason clears") {
	const uint8_t stun = Collect(false, false, true, false);
	KT1_CHECK_EQ(int(stun), int(WHY_STUN));
	KT1_CHECK(!Works(true, stun));                         // radar, sonar, omni
	KT1_CHECK(Works(false, stun));                         // vision, water vision
	const uint8_t two = Collect(true, false, true, false);
	KT1_CHECK(!Works(true, two));
	KT1_CHECK_EQ(int(Shown(two)), int(WHY_TOGGLE));        // the lowest reason is the one named
	KT1_CHECK(!Works(true, Collect(false, false, false, true)));   // the reactivation hold
	KT1_CHECK(!Works(true, Collect(false, true, false, false)));   // an upgrade swap
	KT1_CHECK(Works(true, Collect(false, false, false, false)));   // all clear
	KT1_CHECK_EQ(int(Shown(WHY_NONE)), int(WHY_NONE));
}
