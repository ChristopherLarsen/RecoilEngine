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
	KT1_CHECK(!RepairRefused(f));
	f.damaged = true;
	KT1_CHECK(RepairWanted(f));
	f = {};
	f.fuelShort = true;
	KT1_CHECK(RepairWanted(f));              // refuelling keeps it
	KT1_CHECK(!RepairRefused(f));
	f = {};
	f.shieldDamaged = true;
	KT1_CHECK(RepairWanted(f));              // a damaged shield keeps it
	KT1_CHECK(!RepairRefused(f));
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

KT1_CASE("BLDR-REPAIR-MOVED", "a moved ground unit or moved being-built target is refused; a landed flyer is not") {
	RepairFacts f;
	f.moved = true;
	KT1_CHECK(RepairRefused(f));             // a ground unit that moved
	f = {};
	KT1_CHECK(!RepairRefused(f));            // an unmoved unit
	f.flyer = true;
	f.moved = true;
	KT1_CHECK(!RepairRefused(f));            // a landed flyer is not stopped by movement
	f.airborne = true;
	KT1_CHECK(RepairRefused(f));             // an airborne one is
	f = {};
	f.flyer = true;
	f.beingBuilt = true;
	f.moved = true;
	KT1_CHECK(RepairRefused(f));             // a being-built flyer follows the movement test
	f = {};
	f.beingBuilt = true;
	f.moved = true;
	KT1_CHECK(RepairRefused(f));             // a being-built ground unit follows it too
}

KT1_CASE("BLD-REPAIR-MOVED-AFTER-LOAD", "DS-000025: with the last repair position saved, a target that moves on the first tick after a load is refused") {
	using namespace KT1::Core::Builders;
	KT1_CHECK(RepairMoved(true, true));     // restored cache, target moved: refused before any work
	KT1_CHECK(!RepairMoved(true, false));   // restored cache, target still: repair goes on
	KT1_CHECK(!RepairMoved(false, true));   // no previous tick known (new order): not moved
	RepairFacts f; f.damaged = true; f.moved = RepairMoved(true, true);
	KT1_CHECK(RepairRefused(f));
}

KT1_CASE("BLD-RECLAIM-AIRBORNE", "DS-000163: a finished unit in the air takes no reclaim; a landed or unfinished one does") {
	using namespace KT1::Core::Builders;
	KT1_CHECK(ReclaimRefused(true, false));
	KT1_CHECK(!ReclaimRefused(true, true));
	KT1_CHECK(!ReclaimRefused(false, false));
	KT1_CHECK(!ReclaimRefused(false, true));
}

KT1_CASE("BLD-CAPTURE-AIRBORNE", "DS-000174: a unit in the air takes no capture; a landed one does") {
	using namespace KT1::Core::Builders;
	KT1_CHECK(CaptureRefused(true));
	KT1_CHECK(!CaptureRefused(false));
}
