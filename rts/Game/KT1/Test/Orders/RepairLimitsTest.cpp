/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/RepairLimits.h, engine-free: repair limits (10-069).

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/RepairLimits.h"

using namespace KT1::Core::Orders;

KT1_CASE("REPAIR-LIMITS-AIR", "an airborne aircraft is refused; a landed one is accepted and keeps running while hurt") {
	RepairTarget t; t.health = 50; t.maxHealth = 100; t.aircraft = true; t.airborne = true;
	KT1_CHECK(RepairMayStart(t) == RepairRefusal::Airborne);
	KT1_CHECK(!RepairKeepsRunning(t));
	t.airborne = false;
	KT1_CHECK(RepairMayStart(t) == RepairRefusal::None);
	KT1_CHECK(RepairKeepsRunning(t));
}

KT1_CASE("REPAIR-LIMITS-FULL", "at full health with nothing else to top up, no repair starts and a running one ends") {
	RepairTarget t; t.health = 100; t.maxHealth = 100;
	KT1_CHECK(RepairMayStart(t) == RepairRefusal::NothingToDo);
	KT1_CHECK(!RepairKeepsRunning(t));
}

KT1_CASE("REPAIR-LIMITS-REFUEL-SHIELD", "at full health the repair carries on while refuelling or the shield is damaged") {
	RepairTarget t; t.health = 100; t.maxHealth = 100; t.aircraft = true; t.refuelling = true;
	KT1_CHECK(RepairMayStart(t) == RepairRefusal::None);
	KT1_CHECK(RepairKeepsRunning(t));
	t.refuelling = false; t.hasShield = true; t.shield = 40; t.shieldMax = 100;
	KT1_CHECK(RepairKeepsRunning(t));
	t.shield = 100;
	KT1_CHECK(!RepairKeepsRunning(t));
}

KT1_CASE("REPAIR-LIMITS-BUILDING", "a unit still being built is refused") {
	RepairTarget t; t.health = 10; t.maxHealth = 100; t.beingBuilt = true;
	KT1_CHECK(RepairMayStart(t) == RepairRefusal::BeingBuilt);
}
