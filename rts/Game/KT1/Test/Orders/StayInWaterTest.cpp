/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core cases (03-120): the stay-in-water toggle's parameter test, its command id and name, and its def
// flag. The toggle follows the Dive toggle (ORD-008): a parameter of 1 is on, 0 is off, no parameter flips.

#include <string>

#include "../KT1Test.h"

#include "Game/KT1/Core/OrderRules/GuardLogic.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"

using namespace KT1::Core::Orders;
using KT1::Core::OrderRules::StayInWaterWanted;

KT1_CASE("STAYINWATER-WANTED", "the stay-in-water parameter: 1 on, 0 off, none flips") {
	KT1_CHECK(StayInWaterWanted(true, 1, true) && StayInWaterWanted(true, 1, false));
	KT1_CHECK(!StayInWaterWanted(true, 0, true) && !StayInWaterWanted(true, 0, false));
	KT1_CHECK(StayInWaterWanted(false, 0, false) && !StayInWaterWanted(false, 0, true));
}

KT1_CASE("STAYINWATER-ID", "the game's own stay-in-water id maps both ways and its name parses back") {
	KT1_CHECK(CustomKind(39407) == CommandKind::StayInWater);
	KT1_CHECK(CustomKind(CUSTOM_STAY_IN_WATER) == CommandKind::StayInWater);
	KT1_CHECK_EQ(CustomId(CommandKind::StayInWater), 39407);
	KT1_CHECK(ParseCommandKind("stay_in_water") == CommandKind::StayInWater);
	KT1_CHECK_EQ(std::string(CommandKindName(CommandKind::StayInWater)), std::string("stay_in_water"));
	KT1_CHECK(ParseCommandKind(CommandKindName(CommandKind::StayInWater)) == CommandKind::StayInWater);
}

KT1_CASE("STAYINWATER-DEF", "only a def with the data flag may be given the toggle") {
	DefFacts d;
	KT1_CHECK(!d.Has(DefFlag::StayInWater));
	d.Set(DefFlag::StayInWater, true);
	KT1_CHECK(d.Has(DefFlag::StayInWater));
	d.Set(DefFlag::StayInWater, false);
	KT1_CHECK(!d.Has(DefFlag::StayInWater));
}
