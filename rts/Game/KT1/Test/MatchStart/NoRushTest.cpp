/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the no-rush circle (Core/MatchStart/NoRush.h): DS-000263, DS-000268.

#include "Game/KT1/Core/MatchStart/NoRush.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::MatchStart;

KT1_CASE("START-NO-RUSH-CONTAINS", "PARITY:faf-re Unit::UpdateBlipsInRange: only what lies farther than the radius is outside; no radius holds everything") {
	const NoRush c{100, 200, 50};
	KT1_CHECK(c.Contains(100, 200) && c.Contains(150, 200) && c.Contains(100, 150));
	KT1_CHECK(!c.Contains(151, 200) && !c.Contains(136, 236));
	KT1_CHECK(NoRush{}.Contains(1e6f, -1e6f));
}

KT1_CASE("START-NO-RUSH-OWN-ORDERS", "PARITY:faf-re Sim.cpp:2963-2975: attack-move, launches, teleport, ferry and dock have a target too; switches have none") {
	for (const int32_t cmd : {39404, 39410, 39402, 39260, 39510, 39511, 39570}) KT1_CHECK(TargetOfOwn(cmd, 3) == OwnTarget::Point);
	KT1_CHECK(TargetOfOwn(39510, 1) == OwnTarget::Unit && TargetOfOwn(39500, 1) == OwnTarget::Unit && TargetOfOwn(39406, 4) == OwnTarget::Unit);
	for (const int32_t cmd : {39403, 39405, 39412, 39512, 39300, 39201, 0, 115}) KT1_CHECK(TargetOfOwn(cmd, 3) == OwnTarget::None);
	KT1_CHECK(TargetOfOwn(39404, 0) == OwnTarget::None);
	KT1_CHECK(TargetOfOwn(39402, 6) == OwnTarget::Point);
}

KT1_CASE("START-NO-RUSH-MAP", "PARITY:faf-re CArmyImpl: the map's radius before the default, its offset by start point, in map units") {
	NoRushMap map;
	KT1_CHECK_EQ(NoRushRadius(map, 100), 800.0f);
	const NoRush plain = NoRushAt(map, 1000, 2000, 1, 800);
	KT1_CHECK(plain.x == 1000 && plain.z == 2000 && plain.radius == 800);
	map.radius = 0.0f;
	KT1_CHECK_EQ(NoRushRadius(map, 80), 640.0f);
	map.radius = -1.0f;
	KT1_CHECK_EQ(NoRushRadius(map, 0), 800.0f);
	map.radius = 70.0f;
	map.offsets = {{15, 40}, {-10, -40}};
	KT1_CHECK_EQ(NoRushRadius(map, 100), 560.0f);
	const NoRush second = NoRushAt(map, 1000, 2000, 2, 560);
	KT1_CHECK(second.x == 920 && second.z == 1680 && second.radius == 560);
	for (const int32_t point : {0, 3}) {   // no start point, or one past the list: the start itself
		const NoRush c = NoRushAt(map, 1000, 2000, point, 560);
		KT1_CHECK(c.x == 1000 && c.z == 2000);
	}
}
