/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry DS-000043 cases: a carrier or pad with an order of its own takes no Dock and ends one (faf-re
// Unit::FindPlatform skips a non-idle or submerged platform; CUnitRefuel::Execute aborts on a non-idle one), in Core.

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Carry;

KT1_CASE("CARRY-PLATFORM-IDLE", "a moving carrier or pad is skipped by the scan and ends a Dock; an idle one takes it (DS-000043)") {
	KT1_CHECK(PlatformFree(0, false, true));    // idle, surfaced: the scan takes it
	KT1_CHECK(!PlatformFree(1, false, true));   // a Move order queued: skipped
	KT1_CHECK(!PlatformFree(0, true, true));    // submerged: the scan skips it
	KT1_CHECK(PlatformFree(0, false, false));   // a Dock on an idle platform goes on
	KT1_CHECK(!PlatformFree(2, false, false));  // the platform took orders: the Dock ends
	KT1_CHECK(PlatformFree(0, true, false));    // a dived carrier only holds the landing (port 13-013), the Dock stays
}
