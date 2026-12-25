/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost (KT1CrowdFast 2): the remembered gap test answers as a fresh one, while units move and turn, change
// footprint and class, and the terrain and the path bounds change. The functions are SupComGroundMoveType.cpp's own, cut from
// it at build time; the terrain is a made-up one. The look along the way (kt1crowdfast 64) is asked at the same places. Not covered: that the engine counts terrainVersion at every terrain change.

#include "CrowdShim.h"

#include "Game/KT1/Core/Move/LineSquares.h"
#include "Game/KT1/Core/Move/OpenGround.h"
#include "Game/KT1/Core/Move/ShipDepth.h"
#include "Game/KT1/Core/Move/TrafficChecks.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <catch_amalgamated.hpp>

namespace {

constexpr int MAP = 512;
constexpr float FOOTPRINT_SIDE_EPS = 0.01f;

struct {
	int mapx = MAP, mapy = MAP, mapxm1 = MAP - 1, mapym1 = MAP - 1;
} mapDims;

struct MoveDef {
	int xsize, zsize;
	float maxSlope;
	unsigned pathType = 0;
};
struct CUnit {
	float3 pos;
	const MoveDef* moveDef;
	int id;
};

std::vector<float> slope(MAP * MAP);

struct CMoveMath {
	static float GetPosSpeedMod(const MoveDef& md, unsigned x, unsigned z) {
		return (x < MAP && z < MAP && slope[x + z * MAP] <= md.maxSlope) ? 1.0f : 0.0f;
	}
};

struct {
	int frameNum = 0;
} globalSynced;
[[maybe_unused]] auto* gs = &globalSynced;

bool YieldLog() { return false; }
constexpr bool yieldLogSquares = false;
int CrowdFast() { return 2 + 64; }
bool GapRouteOn() { return true; }

struct CSupComGroundMoveType {
	CUnit* owner = nullptr;
	float footprintX = 0.0f, footprintZ = 0.0f;
	float3 flatFrontDir;
	float HalfSize() const { return 0.5f * std::max(footprintX, footprintZ); }
	bool FootprintBlocked(const float3& pos) const;
	bool FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const;
	bool SquaresImpassable(const KT1::Core::Move::SquareBox& box) const;
	int FindGap(const float3& wp, float3& at) const;
	int RememberedGap(const float3& wp, float3& at) const;
	bool GapAt(const float3& wp, float3& at, float3& dir, bool passing = false) const;
	bool NoWallNear(const float3& p, float within) const;
#include "CrowdGapMemo.inc"
	mutable std::array<GapMemo, 2> gapMemo;
	mutable unsigned char gapMemoNext = 0;
};

#include "CrowdGap.inc"

struct Tally {
	long asked = 0, gaps = 0, different = 0;
	long open = 0, openWide = 0, passingDifferent = 0;
};

// countTerrain false: the terrain changes and nobody counts it
Tally Run(unsigned seed, bool countTerrain) {
	constexpr int UNITS = 400;
	constexpr int STEPS = 200;
	static const MoveDef defs[3] = {{2, 2, 0.5f, 0}, {4, 4, 0.5f, 1}, {2, 2, 0.95f, 2}};
	auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	Dice dice(seed);
	Tally tally;

	const auto terrainChanged = [&] {
		if (countTerrain)
			++KT1::Core::Move::terrainVersion;
	};
	// walls with openings of three squares, and loose rocks
	for (int z = 0; z < MAP; ++z) {
		for (int x = 0; x < MAP; ++x)
			slope[x + z * MAP] = ((z % 24 == 20 && x % 16 >= 3) || dice.Roll(40) == 0) ? 0.9f : 0.1f;
	}
	++KT1::Core::Move::terrainVersion;
	bounds = {};

	std::vector<CUnit> units(UNITS);
	std::vector<CSupComGroundMoveType> moves(UNITS);
	std::vector<std::array<float3, 2>> waypoints(UNITS);

	const auto place = [&](const float3& p) {
		if (dice.Roll(2) == 0)
			return float3(p.x + dice.In(-80.0f, 80.0f), 0.0f, p.z + dice.In(-80.0f, 80.0f));
		const int column = int(p.x / 128.0f), row = int(p.z / 192.0f);   // in an opening
		return float3(column * 128 + 12.0f, 0.0f, (row * 24 + 20) * 8 + 4.0f);
	};
	const auto turn = [&](CSupComGroundMoveType& move) {
		const float angle = dice.In(0.0f, 6.28f);
		move.flatFrontDir = {std::cos(angle), 0.0f, std::sin(angle)};
	};
	for (int i = 0; i < UNITS; ++i) {
		const bool big = dice.Roll(6) == 0;
		units[i] = {{dice.In(400.0f, 3600.0f), 0.0f, dice.In(400.0f, 3600.0f)}, &defs[big], i};
		moves[i].owner = &units[i];
		moves[i].footprintX = big ? 24.0f : 12.0f;
		moves[i].footprintZ = big ? 32.0f : 16.0f;
		turn(moves[i]);
		waypoints[i] = {place(units[i].pos), place(units[i].pos)};
	}

	for (int step = 0; step < STEPS; ++step) {
		// the playable area appears, moves one edge a step while it holds, and goes
		if (step == 60)
			bounds = {true, 800, 800, 3200, 3200};
		if (step > 60 && step < 160) {
			switch (dice.Roll(4)) {
				case 0: { bounds.x0 = dice.In( 400.0f, 1400.0f); } break;
				case 1: { bounds.z0 = dice.In( 400.0f, 1400.0f); } break;
				case 2: { bounds.x1 = dice.In(2600.0f, 3600.0f); } break;
				default: { bounds.z1 = dice.In(2600.0f, 3600.0f); } break;
			}
		}
		if (step == 160)
			bounds = {};
		if (step % 20 == 9) {
			for (int n = 0; n < 4000; ++n)
				slope[dice.Roll(MAP * MAP)] = dice.Roll(3) == 0 ? 0.9f : 0.1f;
			terrainChanged();
		}
		for (int i = 0; i < UNITS; ++i) {
			CSupComGroundMoveType& move = moves[i];
			units[i].pos = units[i].pos + move.flatFrontDir * 1.5f;
			if (dice.Roll(60) == 0)
				waypoints[i] = {waypoints[i][1], place(units[i].pos)};
			if (dice.Roll(20) == 0)
				turn(move);
			if (dice.Roll(200) == 0)
				units[i].moveDef = &defs[dice.Roll(3)];
			if (dice.Roll(200) == 0)
				move.footprintX = dice.In(8.0f, 30.0f);
			if (dice.Roll(200) == 0)
				move.footprintZ = dice.In(8.0f, 30.0f);

			for (const float3& wp: waypoints[i]) {
				float3 freshAt, at, dir;
				const int fresh = move.FindGap(wp, freshAt);
				const bool found = move.GapAt(wp, at, dir);
				++tally.asked;
				tally.gaps += found;
				bool same = found == (fresh >= 0);
				if (same && found)
					same = at.x == freshAt.x && at.y == freshAt.y && at.z == freshAt.z && (fresh == 0 ? dir.x : dir.z) != 0.0f;
				tally.different += !same;

				float3 passAt, passDir;
				const bool passing = move.GapAt(wp, passAt, passDir, true);
				same = passing == (fresh >= 0) && (!passing || (passAt.x == freshAt.x && passAt.z == freshAt.z));
				// open ground round the unit as far as the place: none there
				const bool wide = move.NoWallNear(units[i].pos, (wp - units[i].pos).Length2D());
				tally.passingDifferent += !same || (wide && fresh >= 0);
				tally.open += move.NoWallNear(wp, 0.0f);
				tally.openWide += wide;
			}
		}
	}
	bounds = {};
	return tally;
}

}

TEST_CASE("KT1 crowd: a remembered gap is the gap a fresh test finds")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally tally = Run(seed, true);
		CHECK(tally.different == 0);
		CHECK(tally.asked == 160000);
		CHECK(tally.gaps > 5000);
		CHECK(tally.passingDifferent == 0);
		CHECK(tally.open > 1000);
		CHECK(tally.openWide > 100);
	}
}

TEST_CASE("KT1 crowd: the comparison sees a terrain change that was not counted")
{
	const Tally tally = Run(1, false);
	CHECK(tally.different > 50);
	CHECK(tally.passingDifferent > 0);
}
