/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ECON header head: every config describes its fields, the interfaces compile without the engine, and the deposit
// geometry matches gamedata/deposit_cells.lua and place_rules.lua.

#include <array>
#include <string>
#include <vector>

#include "Game/KT1/Core/BuildSteps/BuildStepsConfig.h"
#include "Game/KT1/Core/Economy/EconomyConfig.h"
#include "Game/KT1/Core/EconomyRules/EconomyRulesConfig.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Game/KT1/Core/Placement/PlacementConfig.h"
#include "Game/KT1/Core/Wrecks/WrecksConfig.h"
#include "Game/KT1/Rules/BuildSteps/BuildStepsApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Economy/EconomyBridge.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Placement;

struct Count {
	std::vector<std::string> names;
	template<class T> void Field(const char* name, T&) { names.emplace_back(name); }
	template<class T, class Fn> void List(const char* name, std::vector<T>& list, Fn&& fn) {
		names.emplace_back(name);
		T item;
		Count inner;
		fn(inner, item);
	}
};

template<class C> size_t Fields() {
	C config;
	Count count;
	config.Describe(count);
	return count.names.size();
}

} // namespace

KT1_CASE("ECOH-CONFIG", "every ECON config describes each of its fields once") {
	KT1_CHECK_EQ(Fields<KT1::Core::Economy::EconomyConfig>(), size_t(9));
	KT1_CHECK_EQ(Fields<KT1::Core::BuildSteps::BuildStepsConfig>(), size_t(19));
	KT1_CHECK_EQ(Fields<KT1::Core::Wrecks::WrecksConfig>(), size_t(11));
	KT1_CHECK_EQ(Fields<KT1::Core::EconomyRules::EconomyRulesConfig>(), size_t(15));
	KT1_CHECK_EQ(Fields<KT1::Core::Placement::PlacementConfig>(), size_t(12));
}

KT1_CASE("ECOH-SNAP", "a footprint's low edge snaps to the nearest grid line; a tie to the even line, or up on the 8 grid") {
	float x = 0, z = 0;
	Snap(1000, 1007, FootprintHalf(4, 4, 0), 16, false, x, z);   // 2 by 2 cells of 16
	KT1_CHECK_EQ(x, 1008.0f);     // low edge 984 is halfway between lines 61 and 62: the even one, 992
	KT1_CHECK_EQ(z, 1008.0f);
	Snap(1000, 1000, FootprintHalf(1, 1, 0), 16, false, x, z);   // one square: the 8 grid, a tie goes up
	KT1_CHECK_EQ(x, 1004.0f);
	Snap(1000, 1000, FootprintHalf(1, 1, 0), 16, true, x, z);    // a fine kind ties to the even line
	KT1_CHECK_EQ(x, 996.0f);
	Snap(-16, -16, FootprintHalf(2, 2, 0), 16, false, x, z);     // below zero too: lines -2 and -1, the even one
	KT1_CHECK_EQ(x, -24.0f);
}

KT1_CASE("ECOH-DEPOSIT", "a deposit matches a footprint nested either way, and a click picks the nearer centre") {
	const std::array<Deposit, 3> points = {Deposit{40, 40}, Deposit{200, 200, 2, 2}, Deposit{56, 40}};
	const Rect one = DepositRect(points[0], 16);
	KT1_CHECK(one.x1 == 32 && one.x2 == 48);
	const Rect two = DepositRect(points[1], 16);
	KT1_CHECK(two.x1 == 184 && two.z2 == 216);
	KT1_CHECK_EQ(Find(points, Rect{32, 32, 64, 64}, 16), 0);
	KT1_CHECK_EQ(Find(points, Rect{192, 192, 208, 208}, 16), 1);
	KT1_CHECK_EQ(Find(points, Rect{40, 32, 56, 48}, 16), -1);   // half over each: refused
	KT1_CHECK_EQ(OnCell(points, 48, 40, 16), 0);                // the shared edge, equal distance: list order
	KT1_CHECK_EQ(OnCell(points, 49, 40, 16), 2);
	KT1_CHECK_EQ(OnCell(points, 100, 40, 16), -1);
	KT1_CHECK(!Overlap(one, DepositRect(points[2], 16)));
	const Half turned = FootprintHalf(4, 2, 1);
	KT1_CHECK(turned.x == 8 && turned.z == 16);
}
