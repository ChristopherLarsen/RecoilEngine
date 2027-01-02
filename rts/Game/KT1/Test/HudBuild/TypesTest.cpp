/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/Types.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::HudBuild;

KT1_CASE("HUD-BUILD-TYPES", "every kind an engineer or commander can build has a type; T4 has its own") {
	// the kinds in the definitions of 2026-12-23 (defs-1235), one name each
	for (const auto& is: {Is("T1-BLD-FAC-AIR"), Is("T2-BLD-ANNEX-NAV", Race::Arachnid), Is("T1-BLD-PGEN"), Is("T1-BLD-MEX", Race::Grey), Is("T1-BLD-HYDRO", Race::Hadean), Is("T1-BLD-PSTOR"), Is("T1-BLD-MSTOR"), Is("T2-BLD-MFAB"), Is("T1-BLD-PD"), Is("T1-BLD-AA"), Is("T1-BLD-TORP"),
			Is("T1-BLD-WALL"), Is("T2-BLD-SHIELD"), Is("T2-BLD-ARTY"), Is("T2-BLD-TML"), Is("T2-BLD-TMD"), Is("T3-BLD-SMD"), Is("T3-BLD-SML"),
			Is("T1-BLD-RADAR"), Is("T1-BLD-SONAR"), Is("T2-BLD-JAM"), Is("T3-BLD-OMNI"), Is("T3-BLD-OPTICS", Race::Grey), Is("T2-NAV-SONAR", Race::Hadean), Is("T1-BLD-AIRPAD"), Is("T2-BLD-ENGSTN"), Is("T3-BLD-GATE")})
		KT1_CHECK(GroupOfRole(is).has_value());
	KT1_CHECK(GroupOf(Is("T2-BLD-ANNEX-LAND"), false) == FACTORIES);
	KT1_CHECK(GroupOf(Is("T3-BLD-OMNI"), false) == SENSORS);
	KT1_CHECK(GroupOf(Is("T3-BLD-SML"), false) == DEFENCE);
	KT1_CHECK(GroupOf(Is("T3-BLD-GATE"), false) == SUPPORT);
	KT1_CHECK(GroupOf(Is("T4-LAND-GIANT"), true) == SUPERS);
	KT1_CHECK(GroupOf({}, false) == SUPPORT);
}

KT1_CASE("HUD-BUILD-LETTERS", "type letters are fixed and B is never an item's") {
	KT1_CHECK_EQ(GROUP_KEYS.size(), size_t(GROUPS));
	KT1_CHECK(GROUP_KEYS[SUPERS] == 'i' && GROUP_KEYS[SLOTS] == 'y' && GROUP_KEYS[SAVED] == 'u');
	KT1_CHECK(GROUP_KEYS.find('b') == std::string_view::npos && ITEM_KEYS.find('b') == std::string_view::npos);
}

KT1_CASE("HUD-BUILD-COST", "short costs") {
	KT1_CHECK_EQ(ShortCost(3), std::string("3"));
	KT1_CHECK_EQ(ShortCost(1500), std::string("1.5k"));
	KT1_CHECK_EQ(ShortCost(2000), std::string("2k"));
	KT1_CHECK_EQ(ShortCost(18000), std::string("18k"));
	KT1_CHECK_EQ(ShortCost(1400000), std::string("1.4M"));
}
