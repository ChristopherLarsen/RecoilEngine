/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: weapons that cannot hit an ordered target keep picking their own (port 06-054).

#include "Game/KT1/Core/Targeting/OrderFollow.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-ORDER-FALLBACK", "06-054: under an attack order only the weapons that can hit the target follow it") {
	KT1_CHECK(WeaponOrderRole(false, false, false) == OrderRole::Free);   // no order: own targets
	KT1_CHECK(WeaponOrderRole(false, true, true) == OrderRole::Follow);   // can hit: takes the ordered target
	KT1_CHECK(WeaponOrderRole(false, true, false) == OrderRole::Free);    // cannot hit: keeps its own targets
	KT1_CHECK(WeaponOrderRole(true, true, true) == OrderRole::Hold);      // hold fire wins
	KT1_CHECK(WeaponOrderRole(true, false, false) == OrderRole::Hold);
	KT1_CHECK(CanTakeGroundOrder(true, false));
	KT1_CHECK(!CanTakeGroundOrder(false, false));                         // anti-air only: free under a ground order
	KT1_CHECK(!CanTakeGroundOrder(true, true));
}
