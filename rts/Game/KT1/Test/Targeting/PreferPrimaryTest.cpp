/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: PrefersPrimaryWeaponTarget, the original's CAcquireTargetTask order.

#include "Game/KT1/Core/Targeting/PreferPrimary.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-PREFER-PRIMARY", "a flagged secondary weapon takes weapon 1's target when it can fire at it") {
	KT1_CHECK(TakePrimaryTarget(true, false, true, true));
	KT1_CHECK(!TakePrimaryTarget(false, false, true, true));   // no flag: its own pick
	KT1_CHECK(!TakePrimaryTarget(true, true, true, true));     // the primary itself
	KT1_CHECK(!TakePrimaryTarget(true, false, false, true));   // the primary has no target
	KT1_CHECK(!TakePrimaryTarget(true, false, true, false));   // no solution: its own pick
}
