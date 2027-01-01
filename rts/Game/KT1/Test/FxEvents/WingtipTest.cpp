/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: a complete wing pair only on the listed aircraft, after explicit names.

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Fx;

namespace {

UnitDefFx Flyer(std::string_view name) {
	UnitDefFx def;
	def.flags = UnitDefFlag::CanFly | UnitDefFlag::Contrail;
	std::copy(name.begin(), name.end(), def.name);
	return def;
}

} // namespace

KT1_CASE("FX-CONTRAIL-WINGPAIR", "the fighter uses left then right, never a nozzle or a partial pair") {
	const UnitDefFx def = Flyer("t1_air_fight_a");
	const std::vector<std::string_view> names{"base", "socket_exhaust_l", "socket_wingtip_r", "socket_exhaust_r", "socket_wingtip_l"};
	std::array<int32_t, CONTRAIL_POINTS> out{};
	KT1_CHECK_EQ(ContrailPieces(names, out), 0);
	KT1_CHECK(FighterWingPair(def, names, out));
	KT1_CHECK(out[0] == 4 && out[1] == 2 && out[2] == -1 && out[3] == -1);
	for (const auto skip : {2, 4}) {
		auto one = names;
		one.erase(one.begin() + skip);
		auto twice = names;
		twice.push_back(names[skip]);
		for (const auto& invalid : {one, twice}) {
			KT1_CHECK_EQ(ContrailPieces(invalid, out), 0);
			KT1_CHECK(!FighterWingPair(def, invalid, out));
			KT1_CHECK(out[0] == -1 && out[1] == -1);
		}
	}
}

KT1_CASE("FX-CONTRAIL-WING-SCOPE", "named trails win and other aircraft keep their own bindings") {
	const std::vector<std::string_view> wings{"socket_wingtip_l", "socket_wingtip_r"};
	std::array<int32_t, CONTRAIL_POINTS> out{};
	auto def = Flyer("t1_air_fight_a");
	auto explicitNames = wings;
	explicitNames.push_back("Contrail1");
	KT1_CHECK_EQ(ContrailPieces(explicitNames, out), 1);
	KT1_CHECK(!FighterWingPair(def, explicitNames, out));
	KT1_CHECK(out[0] == 2 && out[1] == -1);
	KT1_CHECK_EQ(ContrailPieces(wings, out), 0);
	for (const auto name : {"t1_air_fight_x", "t1_air_bomb_a", "t1_air_bomb_z", "t1_air_scout_a", "t3_air_torp_y", "t1_air_fight_a_2"})
		KT1_CHECK(!FighterWingPair(Flyer(name), wings, out));
	for (const auto name : {"t1_air_scout_y", "t1_air_fight_y", "t2_air_fight_y", "t3_air_fight_y", "t3_air_hbomb_y", "t1_air_fight_z"}) {
		KT1_CHECK_EQ(ContrailPieces(wings, out), 0);
		KT1_CHECK(FighterWingPair(Flyer(name), wings, out));
		KT1_CHECK(out[0] == 0 && out[1] == 1);
	}
	out.fill(-1);
	def.flags = UnitDefFlag::CanFly;
	KT1_CHECK(!FighterWingPair(def, wings, out));
	def.flags = UnitDefFlag::Contrail;
	KT1_CHECK(!FighterWingPair(def, wings, out));
	KT1_CHECK(out[0] == -1 && out[1] == -1);
}
