/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Builders WorkWeapons: a command unit's fitted weapons while it works (V19).

#include "Game/KT1/Core/Builders/WorkWeapons.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Builders::WorkOff;

KT1_CASE("BLDR-WORK-WEAPONS", "fitted weapons go off on a build and stay off while the unit builds, enhances or reclaims") {
	constexpr int32_t EVERY = 15;
	KT1_CHECK_EQ(WorkOff(0, 100, EVERY, false, true), 0);      // reclaiming or enhancing alone switches nothing off
	int32_t look = WorkOff(0, 100, EVERY, true, false);        // a build starts
	KT1_CHECK_EQ(look, 115);
	KT1_CHECK_EQ(WorkOff(look, 101, EVERY, false, false), 115);   // over between two looks: off until the next
	KT1_CHECK_EQ(WorkOff(look, 115, EVERY, false, false), 0);
	look = WorkOff(look, 115, EVERY, false, true);             // the build ran into an upgrade or a reclaim
	KT1_CHECK_EQ(look, 130);
	KT1_CHECK_EQ(WorkOff(look, 130, EVERY, false, false), 0);
}
