/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/Types.h"

using namespace KT1::Core::HudBuild;

KT1_CASE("HUD-BUILD-TYPES", "every kind an engineer or commander can build has a type; T4 has its own") {
	// the kinds in the definitions of 2026-12-23 (defs-1235), one name each
	for (const char* name: {"t1_fac_air_a", "t2_sfac_nav_x", "t1_pgen_a", "t1_mex_y", "t1_hydro_z", "t1_estor_a", "t1_mstor_a", "t2_mfab_a",
			"t1_pd_a", "t1_aa_a", "t1_torp_a", "t1_wall_a", "t2_shield_a", "t2_arty_a", "t2_tml_a", "t2_abm_a", "t3_sabm_a", "t3_strike_a",
			"t1_radar_a", "t1_sonar_a", "t2_counter_a", "t3_omni_a", "t3_optics_a", "t2_nav_sonar_a",
			"t1_airpad_a", "t2_engstn_a", "t3_gate_a"})
		KT1_CHECK(GroupOfKind(name).has_value());
	KT1_CHECK(GroupOf("t2_sfac_land_a", false) == FACTORIES);
	KT1_CHECK(GroupOf("t3_omni_a", false) == SENSORS);
	KT1_CHECK(GroupOf("t3_strike_a", false) == DEFENCE);
	KT1_CHECK(GroupOf("t3_gate_a", false) == SUPPORT);
	KT1_CHECK(GroupOf("t4_land_mega_a", true) == SUPERS);
	KT1_CHECK(GroupOf("odd", false) == SUPPORT);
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
