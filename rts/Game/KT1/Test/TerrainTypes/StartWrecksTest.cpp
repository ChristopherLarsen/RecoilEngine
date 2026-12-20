/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/TerrainTypes/StartWrecks.h and the playable rectangle a map's row gives (MapTerrain), engine-free.

#include "../KT1Test.h"

#include "Game/KT1/Core/TerrainTypes/StartWrecks.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <cmath>
#include <limits>
#include <vector>

using namespace KT1::Core::TerrainTypes;

namespace {
	constexpr float MAP = 4096;   // a 512 x 512 map in world units

	// a centre group like the original's: one large wreck and five small ones, 3649.5 metal in all
	std::vector<StartWreck> Centre() {
		return {
			{"pm_wreck_struct_x", 2052, 2052, 0, 2700, 0, 9000},
			{"pm_wreck_struct_m", 2092, 2092, 0, 360, 0, 2205},
			{"pm_wreck_struct_s", 2092, 2020, 0, 225, 0, 1170},
			{"pm_wreck_struct_s", 1996, 2028, 0, 67.5f, 0, 472.5f},
			{"pm_wreck_struct_s", 2004, 2084, 0, 225, 0, 1170},
			{"pm_wreck_struct_s", 1996, 2012, 0, 72, 0, 9},
		};
	}
}

KT1_CASE("TERRAIN-START-WRECKS", "a map's start wrecks are placed in file order at full value") {
	int refused = -1;
	const std::vector<WreckPlacement> plan = PlanStartWrecks(Centre(), MAP, MAP, &refused);
	KT1_CHECK_EQ(plan.size(), static_cast<size_t>(6));
	KT1_CHECK_EQ(refused, 0);
	float metal = 0, energy = 0;
	for (const WreckPlacement& p : plan) {
		metal += p.metal;
		energy += p.energy;
	}
	KT1_CHECK(std::fabs(metal - 3649.5f) < 0.01f);
	KT1_CHECK(energy == 0);
	KT1_CHECK(plan[0].feature == "pm_wreck_struct_x" && plan[0].x == 2052 && plan[0].z == 2052 && plan[0].health == 9000);
	KT1_CHECK(plan[5].x == 1996 && plan[5].z == 2012 && plan[5].metal == 72);
}

KT1_CASE("TERRAIN-START-WRECKS-REFUSE", "a start wreck off the map, unnamed or with a bad value is skipped") {
	const float nan = std::numeric_limits<float>::quiet_NaN();
	std::vector<StartWreck> rows = {
		{"", 10, 10, 0, 5, 0, 0},
		{"w", -1, 10, 0, 5, 0, 0},
		{"w", 10, MAP, 0, 5, 0, 0},
		{"w", 10, 10, 0, -5, 0, 0},
		{"w", 10, 10, 0, nan, 0, 0},
		{"w", 10, 10, 0, 5, -1, 0},
		{"w", 10, 10, 0, 5, 0, -1},
		{"w", 0, 0, 0, 0, 0, 0},   // the map's corner, no value: placed
	};
	int refused = 0;
	const std::vector<WreckPlacement> plan = PlanStartWrecks(rows, MAP, MAP, &refused);
	KT1_CHECK_EQ(plan.size(), static_cast<size_t>(1));
	KT1_CHECK_EQ(refused, 7);
	KT1_CHECK(PlanStartWrecks({}, MAP, MAP).empty());
}

KT1_CASE("TERRAIN-PLAYABLE-ROW", "a map row's playable rectangle bounds orders and sites, all zeros is the whole map") {
	// the original's AREA_1 of a 512 x 512 map: RECTANGLE(4, 120, 508, 396) map units, 8 world units each
	float play[4] = {0, 0, 0, 0};
	const float area[4] = {32, 960, 4064, 3168};
	KT1_CHECK(SetLimits(play, area, MAP, MAP));
	const PlayableRect rect{true, play[0], play[1], play[2], play[3]};
	KT1_CHECK(rect.Contains(2048, 2048) && rect.Contains(32, 960));
	KT1_CHECK(!rect.Contains(2048, 900) && !rect.Contains(2048, 3168) && !rect.Contains(4064, 2048));
	KT1_CHECK(rect.FitsSite(2048, 3100, 60, 60) && !rect.FitsSite(2048, 3150, 60, 60));
	float whole[4] = {1, 1, 1, 1};
	const float none[4] = {0, 0, 0, 0};
	KT1_CHECK(SetLimits(whole, none, MAP, MAP) && whole[2] == 0);
	const float inverted[4] = {100, 100, 50, 50};
	KT1_CHECK(!SetLimits(play, inverted, MAP, MAP) && play[2] == 4064);
}
