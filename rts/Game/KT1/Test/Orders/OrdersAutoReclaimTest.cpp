/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: DS-000041, patrol and attack-move auto-reclaim skip a def marked eco_reclaimable = "0".

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/AutoReclaim.h"

using namespace KT1::Core::Orders;

KT1_CASE("ORD-DS41-AUTO-RECLAIM-EXCLUDES", "eco_reclaimable 0 defs are never auto-reclaim targets (DS-000041)") {
	KT1_CHECK(!AutoReclaimable(true, "0"));   // commander, support command, air pad
	KT1_CHECK(AutoReclaimable(true, nullptr)); // ordinary tank or engineer
	KT1_CHECK(AutoReclaimable(true, "1"));
	KT1_CHECK(!AutoReclaimable(false, nullptr));
	KT1_CHECK(!AutoReclaimable(false, "1"));
}
