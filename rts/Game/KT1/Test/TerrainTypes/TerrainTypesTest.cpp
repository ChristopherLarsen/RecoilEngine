/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/TerrainTypes/TerrainTypes.h, engine-free (05-036). The lava row is the spec's example tuning, near the
// shipped Lava01: code 230, blocking, height offset -0.16, health -0.021 of max health per second.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace KT1::Core::TerrainTypes;
using KT1::Core::Rate;

KT1_CASE("TERRAIN-FX-FAMILY", "terrain effects use the local palette when known and otherwise defer to the map") {
	KT1_CHECK(EffectBiome("Lava") == "ember" && EffectBiome("Tundra") == "tundra");
	KT1_CHECK(EffectBiome("RedRock") == "badlands" && EffectBiome("Desert") == "dunes");
	KT1_CHECK(EffectBiome("Evergreen") == "meadow" && EffectBiome("Tropical") == "meadow");
	KT1_CHECK(EffectBiome("Ground").empty() && EffectBiome("Default").empty());
}

namespace {
	constexpr int W = 4;
	constexpr int H = 3;
	constexpr int LAVA = 230;
	constexpr float PERIOD = 1.05f;   // fractional override for the health calculation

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

KT1_RATE_CASE("TERRAIN-ELAPSED", "rounded terrain intervals use the actual simulation time") {
	const auto lava = LavaTable()[LAVA];
	for (const float requested: {1.0f, PERIOD}) {
		const int every = Rate::Every(requested);
		const float perUpdate = HealthDelta(lava, 1000.0f, Rate::Seconds(every));
		KT1_CHECK(std::abs(10 * perUpdate + 21 * Rate::Seconds(every * 10)) < 0.001f);
	}
}

KT1_CASE("TERRAIN-LIMITS", "script edits clip to the map, reject empty areas and allow an explicit reset") {
	float rect[4] = {};
	KT1_CHECK(SetLimits(rect, {-20, 4, 100, 66}, 64, 48));
	KT1_CHECK(rect[0] == 0 && rect[1] == 4 && rect[2] == 64 && rect[3] == 48);
	KT1_CHECK(!SetLimits(rect, {22, 4, 10, 38}, 64, 48));
	KT1_CHECK(!SetLimits(rect, {70, 4, 80, 38}, 64, 48));
	KT1_CHECK(rect[0] == 0 && rect[1] == 4 && rect[2] == 64 && rect[3] == 48);
	const PlayableRect bounds{true, rect[0], rect[1], rect[2], rect[3]};
	KT1_CHECK(bounds.Contains(0, 4));
	KT1_CHECK(!bounds.Contains(64, 4));
	KT1_CHECK(!bounds.Contains(0, 48));
	KT1_CHECK(bounds.FitsSite(56, 28, 8, 16));
	KT1_CHECK(!bounds.FitsSite(56, 28, 16, 8));
	KT1_CHECK(SetLimits(rect, {0, 0, 0, 0}, 64, 48));
	KT1_CHECK(rect[0] == 0 && rect[1] == 0 && rect[2] == 0 && rect[3] == 0);
	KT1_CHECK(PlayableRect{}.Contains(200, 100));
}

KT1_CASE("TERRAIN-MAP-TYPES", "archive filenames resolve zone keys and flagged zones block even at positive speed") {
	KT1_CHECK(MapStem("maps/molten_basin.smf") == "molten_basin");
	KT1_CHECK(MapStem("maps\\molten_basin.smf") == "molten_basin");
	KT1_CHECK(MapStem("plain") == "plain");
	KT1_CHECK(MatchesMap("molten_basin", "molten_basin", "Molten Basin 0.0.2"));
	KT1_CHECK(MatchesMap("Molten Basin", "other", "Molten Basin 0.0.2"));
	KT1_CHECK(!MatchesMap("frostbite", "frostbite_tundra", "frostbite_tundra 0.0.2"));
	KT1_CHECK(Blocks(true, 1.0f));
	KT1_CHECK(Blocks(false, 0.0f));
	KT1_CHECK(!Blocks(false, 0.75f));
}

KT1_CASE("TERRAIN-FOOTPRINT", "unit terrain and health sample the rounded footprint origin, with no edge clamping") {
	const auto grid = Grid();
	KT1_CHECK_EQ(static_cast<int>(FootprintType(grid, W, H, 48, 32, 2, 2, 8)), LAVA);
	KT1_CHECK_EQ(static_cast<int>(FootprintType(grid, W, H, 48, 32, 4, 2, 8)), LAVA);
	KT1_CHECK_EQ(static_cast<int>(FootprintType(grid, W, H, 48, 32, 2, 6, 8)), 1);
	KT1_CHECK_EQ(FootprintCell(36, 2, 8), 2);
	KT1_CHECK_EQ(FootprintCell(35, 2, 8), 1);
	KT1_CHECK_EQ(FootprintCell(0, 2, 8), -1);
	KT1_CHECK_EQ(PointCell(-0.1f, 16), -1);
	KT1_CHECK_EQ(PointCell(0.0f, 16), 0);
}

KT1_CASE("TERRAIN-PATH-BOUNDS", "04-047: route nodes stay inside the playable rectangle by footprint span") {
	const PlayableRect limited{true, 80, 40, 240, 200};
	KT1_CHECK(limited.AllowsStep(120, 120, 88, 192, 8));   // exact contact
	KT1_CHECK(!limited.AllowsStep(120, 120, 88, 192, 16));
	KT1_CHECK(!limited.AllowsStep(120, 120, 79, 120, 8));   // detour outside, even with a valid final goal
	KT1_CHECK(!limited.AllowsStep(120, 120, 233, 120, 8));
	KT1_CHECK(!limited.AllowsStep(120, 120, 120, 47, 8));
	KT1_CHECK(!limited.AllowsStep(120, 120, 120, 193, 8));
	KT1_CHECK(limited.AllowsStep(40, 120, 48, 120, 8));     // spawned outside, able to return
	KT1_CHECK(limited.AllowsStep(80, 120, 120, 120, 8));
	KT1_CHECK(PlayableRect{}.AllowsStep(120, 120, 48, 120, 8));
}

KT1_CASE("TERRAIN-PUSH-BOUNDS", "collision pushes respect scripted margins and preserve motion along the edge") {
	const PlayableRect limited{true, 80, 40, 240, 200};
	float dx = 9, dz = -4;
	limited.ClipPush(230, 120, 8, dx, dz);
	KT1_CHECK(dx == 2 && dz == -4);
	dx = -3;
	limited.ClipPush(88, 48, 8, dx, dz);
	KT1_CHECK(dx == 0 && dz == 0);
	dx = 5;
	limited.ClipPush(40, 120, 8, dx, dz);
	KT1_CHECK(dx == 5 && dz == 0);
	PlayableRect{}.ClipPush(230, 120, 8, dx, dz);
	KT1_CHECK(dx == 5 && dz == 0);
}

KT1_CASE("TERRAIN-TYPES-ORDER", "move, patrol, fight and attack orders onto a blocking cell are refused, onto a free cell allowed") {
	const Table table = LavaTable();
	const std::vector<uint8_t> grid = Grid();
	constexpr int CELL = 16;   // DESIGN: the type map cell in world units (SQUARE_SIZE * 2, as MapTerrain passes)
	const PlayableRect open;   // unbounded
	const auto allowed = [&table, &grid](int id, int params, float x, float z, const PlayableRect& rect) {
		return OrderAllowed(table, grid, W, H, CELL, id, params, x, z, rect);
	};
	// the production gate MapTerrain::Allowed calls (Core::TerrainTypes::OrderAllowed): every ground command is
	// refused on the lava cell (2, 1), allowed on a Default cell (0, 0)
	for (const int id : std::array<int, 4>{CMD_MOVE, CMD_PATROL, CMD_FIGHT, CMD_ATTACK}) {
		KT1_CHECK(!allowed(id, 3, 40.0f, 24.0f, open));   // lava cell centre: refused
		KT1_CHECK(allowed(id, 3, 8.0f, 8.0f, open));      // Default cell centre: allowed
	}
	KT1_CHECK(!allowed(CMD_MOVE, 3, 32.0f, 16.0f, open));   // the lava cell's near corner truncates to the same cell
	KT1_CHECK(allowed(CMD_ATTACK, 1, 40.0f, 24.0f, open));  // no position (a unit target): allowed even on lava
	KT1_CHECK(allowed(25, 3, 40.0f, 24.0f, open));          // a non-ground command: allowed on lava
	KT1_CHECK(allowed(-1, 3, 40.0f, 24.0f, open));          // a build order (id < 0): blocking is not its gate
	const PlayableRect bounded{true, 0.0f, 0.0f, 63.0f, 47.0f};
	KT1_CHECK(!allowed(CMD_MOVE, 3, 63.0f, 8.0f, bounded));
	KT1_CHECK(!allowed(-1, 3, 100.0f, 8.0f, bounded));      // a build order outside the playable rectangle
	KT1_CHECK(!allowed(CMD_MOVE, 3, 100.0f, 8.0f, bounded));   // a ground order outside it, on free ground
	KT1_CHECK(!allowed(CMD_MOVE, 3, 40.0f, 24.0f, bounded));   // a ground order inside it, on lava
	KT1_CHECK(allowed(CMD_MOVE, 3, 8.0f, 8.0f, bounded));      // a ground order inside it, on free ground
}

KT1_CASE("TERRAIN-ORDER-OUTSIDE", "a player's order on a point outside the playable rectangle is dropped, whatever gives it; inside it is obeyed") {
	using namespace KT1::Core::TerrainTypes;
	const PlayableRect r{true, 32.0f, 64.0f, 4064.0f, 3168.0f};
	const auto allowed = [&r](int id, std::vector<float> params) { return PlayerOrderInside(r, id, params); };
	constexpr int FORMATION = 39410, AMOVE = 39404, INSERT = 1, REMOVE = 2;   // DESIGN: order ids
	for (const int id: std::array<int, 7>{CMD_MOVE, CMD_PATROL, CMD_FIGHT, CMD_ATTACK, AMOVE, FORMATION, -12}) {
		KT1_CHECK(!allowed(id, {500.0f, 0.0f, 3296.0f}));   // 16 map units past the far side
		KT1_CHECK(!allowed(id, {10.0f, 0.0f, 500.0f}));
		KT1_CHECK(allowed(id, {500.0f, 0.0f, 3136.0f}));    // 4 map units inside it
		KT1_CHECK(PlayerOrderInside(PlayableRect{}, id, std::vector<float>{10.0f, 0.0f, 5000.0f}));   // no rectangle
	}
	KT1_CHECK(allowed(CMD_ATTACK, {5.0f}));                 // a unit, not a place
	KT1_CHECK(allowed(REMOVE, {5.0f, 6.0f, 7.0f}));         // three tags, not a place
	KT1_CHECK(!allowed(INSERT, {0.0f, 10.0f, 0.0f, 500.0f, 0.0f, 3296.0f}));
	KT1_CHECK(allowed(INSERT, {0.0f, 10.0f, 0.0f, 500.0f, 0.0f, 3136.0f}));
	KT1_CHECK(allowed(INSERT, {0.0f, 20.0f, 0.0f, 5.0f}));
	// a ferry order names two points, and each is asked (faf-re orders them one by one)
	constexpr int FERRY = 39402;                            // DESIGN: order id
	KT1_CHECK(allowed(FERRY, {500.0f, 0.0f, 500.0f, 900.0f, 0.0f, 3136.0f}));
	KT1_CHECK(!allowed(FERRY, {500.0f, 0.0f, 500.0f, 900.0f, 0.0f, 3296.0f}));
	KT1_CHECK(!allowed(FERRY, {500.0f, 0.0f, 3296.0f, 900.0f, 0.0f, 500.0f}));
	KT1_CHECK(!allowed(INSERT, {0.0f, 39402.0f, 0.0f, 500.0f, 0.0f, 500.0f, 900.0f, 0.0f, 3296.0f}));
	KT1_CHECK(ChosenPoints(FERRY, 3) == 1 && ChosenPoints(CMD_MOVE, 6) == 1);
}

KT1_CASE("TERRAIN-SCAR-PICK", "an explosion with no scar list picks only the scorch marks, never a dressing image") {
	using namespace KT1::Core::TerrainTypes;
	KT1_CHECK(ExplosionScarCount(93) == 20);     // scorch 1-20, dressing 21-92, the normal-only image 93
	KT1_CHECK(ExplosionScarCount(4) == 4);       // a smaller atlas keeps all it has
	KT1_CHECK(ExplosionScarCount(0) == 0);
}

KT1_CASE("TERRAIN-HEALTH-DIRECT", "the ground's health change moves health itself, stops at full and ends at 0 (DS-000147)") {
	KT1_CHECK_EQ(HealthAfter(500.0f, 1000.0f, -20.0f), 480.0f);
	KT1_CHECK_EQ(HealthAfter(10.0f, 1000.0f, -20.0f), 0.0f);
	KT1_CHECK_EQ(HealthAfter(990.0f, 1000.0f, 20.0f), 1000.0f);
}
