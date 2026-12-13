/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Builders RepairHold: when a repair holds on and when it is refused (port 10-069).

#include "Game/KT1/Core/Builders/RepairHold.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Builders::RepairFacts;
using KT1::Core::Builders::RepairRefused;
using KT1::Core::Builders::RepairWanted;

KT1_CASE("BLDR-REPAIR-HOLD", "a full-health target still holds a repair while short of fuel or with a damaged shield") {
	RepairFacts f;
	KT1_CHECK(!RepairWanted(f));             // full health, full tank, shield whole: the repair ends
	f.damaged = true;
	KT1_CHECK(RepairWanted(f));
	f = {};
	f.fuelShort = true;
	KT1_CHECK(RepairWanted(f));              // refuelling keeps it
	f = {};
	f.shieldDamaged = true;
	KT1_CHECK(RepairWanted(f));              // a damaged shield keeps it
}

KT1_CASE("BLDR-REPAIR-AIRBORNE", "an airborne flyer is refused; landed, unbuilt or ground units are not") {
	RepairFacts f;
	f.flyer = true;
	f.airborne = true;
	KT1_CHECK(RepairRefused(f));
	f.airborne = false;
	KT1_CHECK(!RepairRefused(f));            // landed
	f.airborne = true;
	f.beingBuilt = true;
	KT1_CHECK(!RepairRefused(f));            // still being built
	f = {};
	f.airborne = true;
	KT1_CHECK(!RepairRefused(f));            // not a flyer
}
