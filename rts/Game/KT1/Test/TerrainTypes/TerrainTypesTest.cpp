/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/TerrainTypes/TerrainTypes.h, engine-free (05-036). The lava row is the spec's example tuning, near the
// shipped Lava01: code 230, blocking, height offset -0.16, health -0.021 of max health per second.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <cmath>
#include <cstdint>
#include <vector>

using namespace KT1::Core::TerrainTypes;
using KT1::Core::Rate;

namespace {
	constexpr int W = 4;
	constexpr int H = 3;
	constexpr int LAVA = 230;
	constexpr float PERIOD = 1.05f;   // DESIGN: terrain_period_s (near the original's 1.0, never equal)

	Table LavaTable() {
		Table table = DefaultTable();
		table[LAVA] = {"lava", static_cast<uint8_t>(LAVA), true, -0.16f, -0.021f};
		return table;
	}

	// a 4x3 type grid, Default (1) everywhere but one lava cell at (2, 1)
	std::vector<uint8_t> Grid() {
		std::vector<uint8_t> grid(static_cast<size_t>(W * H), 1);
		grid[static_cast<size_t>(1 * W + 2)] = LAVA;
		return grid;
	}
}

KT1_CASE("TERRAIN-TYPES-LAVA", "a lava cell is code 230, blocking, with offset -0.16; off the grid is code 1 with offset 0") {
	const Table table = LavaTable();
	const std::vector<uint8_t> grid = Grid();
	KT1_CHECK_EQ(static_cast<int>(table.size()), 256);
	KT1_CHECK_EQ(RowAt(table, 1).name, std::string("Default"));
	KT1_CHECK_EQ(static_cast<int>(TypeAt(grid, W, H, 2, 1)), LAVA);
	KT1_CHECK(IsBlocking(RowAt(table, TypeAt(grid, W, H, 2, 1))));
	KT1_CHECK_EQ(OffsetAt(table, grid, W, H, 2, 1), -0.16f);
	KT1_CHECK_EQ(OffsetAt(RowAt(table, LAVA)), -0.16f);
	KT1_CHECK_EQ(static_cast<int>(TypeAt(grid, W, H, -1, 0)), 1);
	KT1_CHECK_EQ(static_cast<int>(TypeAt(grid, W, H, W, 0)), 1);
	KT1_CHECK_EQ(static_cast<int>(TypeAt(grid, W, H, 0, -1)), 1);
	KT1_CHECK_EQ(static_cast<int>(TypeAt(grid, W, H, 0, H)), 1);
	KT1_CHECK_EQ(OffsetAt(table, grid, W, H, -1, -1), 0.0f);
	KT1_CHECK_EQ(OffsetAt(table, grid, W, H, W, H), 0.0f);
	KT1_CHECK(!IsBlocking(RowAt(table, TypeAt(grid, W, H, -1, -1))));
}

KT1_RATE_CASE("TERRAIN-TYPES-HEALTH", "lava takes 0.021 x maxHealth x 1.05 s per terrain period at 30 and 10 steps/s, until lethal") {
	const Table table = LavaTable();
	const Row& lava = RowAt(table, LAVA);
	const float delta = HealthDelta(lava, 1000.0f, PERIOD);
	KT1_CHECK(std::abs(delta + 22.05f) < 0.01f);   // -0.021 * 1000 * 1.05
	KT1_CHECK_EQ(HealthDelta(RowAt(table, 1), 1000.0f, PERIOD), 0.0f);

	const int every = Rate::Every(PERIOD);   // the steps of one terrain period at this pass's rate
	float health = 1000.0f;
	int visits = 0;
	for (int step = 1; step <= every * 10; ++step) {
		if (step % every != 0) continue;
		health += HealthDelta(lava, 1000.0f, PERIOD);
		++visits;
	}
	KT1_CHECK_EQ(visits, 10);
	KT1_CHECK(std::abs(health - (1000.0f - 10.0f * 22.05f)) < 0.1f);

	while (health > 0.0f && visits < 1000) {
		health += HealthDelta(lava, 1000.0f, PERIOD);
		++visits;
	}
	KT1_CHECK(health <= 0.0f);   // lethal at or below zero
	KT1_CHECK_EQ(visits, 46);    // 45 periods leave 7.75 health, the 46th kills
}

KT1_CASE("TERRAIN-TYPES-ORDER", "the order gate's predicate refuses a blocking cell and allows a free one") {
	const Table table = LavaTable();
	const std::vector<uint8_t> grid = Grid();
	// MapTerrain's AllowCommand refuses a move, patrol, fight or attack whose target the predicate marks blocking
	const auto allowed = [&table, &grid](int x, int z) { return !IsBlockingAt(table, grid, W, H, x, z); };
	KT1_CHECK(!allowed(2, 1));   // lava: refused
	KT1_CHECK(allowed(0, 0));    // Default: allowed
	KT1_CHECK(allowed(3, 2));    // Default: allowed
}
