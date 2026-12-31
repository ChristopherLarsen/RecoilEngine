/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost (KT1CrowdFast 2): the remembered gap test answers as a fresh one, while units move and turn, change
// footprint and class, and the terrain and the path bounds change. The functions are SupComGroundMoveType.cpp's own, cut from
// it at build time; the terrain is a made-up one. The look along the way (kt1crowdfast 64) is asked at the same places.
// The look for a gap between structures (kt1crowdfast 256) answers as the plain one while structures come and go.
// A written height counts terrainVersion
// (CReadMap::SetHeight). Not covered: that the engine's other changes of the terrain count it.

#include "CrowdShim.h"

#include <cstring>

#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/Field.h"
#include "Game/KT1/Core/Move/LineSquares.h"
#include "Game/KT1/Core/Move/OpenGround.h"
#include "Game/KT1/Core/Move/PathProbe.h"
#include "Game/KT1/Core/Move/ShipDepth.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Move/TrafficChecks.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <catch_amalgamated.hpp>

namespace KT1 { static Core::Move::Field field; }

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
struct UnitDef { int xsize = 2, zsize = 2; };
struct ThreadPool { static constexpr int MAX_THREADS = 2; static int GetThreadNum() { return 0; } };
struct CSolidObject {
	bool immobile = false;
	bool ignored = false;   // a structure that the move class ignores
};
struct CUnit: CSolidObject {
	CUnit() = default;
	CUnit(const float3& pos, const MoveDef* md, int id): pos(pos), moveDef(md), id(id) {}
	float3 pos;
	const MoveDef* moveDef = nullptr;
	int id = 0;
	const UnitDef* unitDef = nullptr;
};
struct {
	std::vector<std::vector<const CSolidObject*>> cells = std::vector<std::vector<const CSolidObject*>>(MAP * MAP);
	const std::vector<const CSolidObject*>& GetCellUnsafeConst(int i) const { return cells[i]; }
	void Insert(int i, const CSolidObject* o) { KT1::field.Insert(i, o->immobile); cells[i].push_back(o); }
	void Erase(int i, const CSolidObject* o) {
		std::erase(cells[i], o);
		if (cells[i].empty())
			KT1::field.Vacated(i);
	}
} groundBlockingObjectMap;
float StructGapWidth(const CUnit* u) { return std::max(u->unitDef->xsize, u->unitDef->zsize) * SQUARE_SIZE; }
constexpr int SGAP_MAX_LENGTH = 24;

std::vector<float> slope(MAP * MAP);

struct CMoveMath {
	static float GetPosSpeedMod(const MoveDef& md, unsigned x, unsigned z) {
		return (x < MAP && z < MAP && slope[x + z * MAP] <= md.maxSlope) ? 1.0f : 0.0f;
	}
	static bool IgnoresStructure(const MoveDef&, const CSolidObject* o) { return o->ignored; }
};

struct {
	int frameNum = 0;
} globalSynced;
[[maybe_unused]] auto* gs = &globalSynced;

bool YieldLog() { return false; }
constexpr bool yieldLogSquares = false;
int crowdFast = 2 + 64;
int CrowdFast() { return crowdFast; }
bool GapRouteOn() { return true; }
bool TwoWideOn() { return true; }   // the opening for two is looked for and remembered as the others
constexpr int TWO_WIDE = 2;

struct CSupComGroundMoveType {
	CUnit* owner = nullptr;
	float footprintX = 0.0f, footprintZ = 0.0f;
	float3 flatFrontDir;
	float HalfSize() const { return 0.5f * std::max(footprintX, footprintZ); }
	bool FootprintBlocked(const float3& pos) const;
	bool FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const;
	bool SquaresImpassable(const KT1::Core::Move::SquareBox& box) const;
	int FindGap(const float3& wp, float3& at) const;
	int FindTwoWide(const float3& p, float3& at) const;
	bool GroupComesThrough(const float3&, const float3&) const { return true; }   // the traffic is not tested here
	int RememberedGap(const float3& wp, float3& at) const;
	bool GapAt(const float3& wp, float3& at, float3& dir, bool passing = false) const;
	bool NoWallNear(const float3& p, float within) const;
	int GapAxisAt(const float3& wp, float3& at, bool passing) const;
	int StructGapOpen() const;
	bool NoStructureNear(const float3& p, float within) const;
	bool StructureGapAt(const float3& p, float3& at, float3& dir, float& depth) const;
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
					same = at.x == freshAt.x && at.y == freshAt.y && at.z == freshAt.z && ((fresh & 1) == 0 ? dir.x : dir.z) != 0.0f;   // the axis is the lowest bit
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

namespace {

struct StructureTally {
	long asked = 0, gaps = 0, different = 0;
	long none = 0, missed = 0;   // looks round a unit without a structure, and gaps found on such a look
};

// counted false: the field is not told of the structures that come
StructureTally RunStructures(unsigned seed, bool counted)
{
	constexpr float LOOK = SQUARE_SIZE * 15.0f;
	static const MoveDef defs[2] = {{2, 2, 0.5f, 0}, {4, 4, 0.5f, 1}};
	static const UnitDef sizes[2] = {{2, 3}, {4, 5}};
	Dice dice(seed);
	StructureTally tally;
	const int pathProbe = KT1::Core::Move::matchSpeed.pathProbe;
	KT1::field.Reset(MAP, MAP);
	for (auto& cell: groundBlockingObjectMap.cells)
		cell.clear();
	for (float& s: slope)
		s = dice.Roll(400) == 0 ? 0.9f : 0.1f;

	struct Body: CSolidObject { int x, z, side; bool there = false; };
	std::vector<Body> bodies(1500);
	const auto put = [&](Body& b, bool there) {
		for (int z = b.z; z < b.z + b.side; ++z) {
			for (int x = b.x; x < b.x + b.side; ++x) {
				if (there && !counted)
					groundBlockingObjectMap.cells[z * MAP + x].push_back(&b);
				else if (there)
					groundBlockingObjectMap.Insert(z * MAP + x, &b);
				else
					groundBlockingObjectMap.Erase(z * MAP + x, &b);
			}
		}
		b.there = there;
	};
	// structures in rows with openings of 1 to 6 squares in a corner of the map, some at its edge; mobile units all over
	const auto place = [&](Body& b, int i) {
		b.immobile = i % 3 != 0;
		b.ignored = b.immobile && dice.Roll(8) == 0;
		b.side = b.immobile ? 3 + dice.Roll(3) : 2;
		const int span = b.immobile ? MAP / 2 : MAP;
		b.x = b.immobile ? dice.Roll(span / 8) * 8 + dice.Roll(2) : dice.Roll(span - 8);
		b.z = b.immobile ? dice.Roll(span / 8) * 8 : dice.Roll(span - 8);
		put(b, true);
	};
	for (int i = 0; i < int(bodies.size()); ++i)
		place(bodies[i], i);

	for (int step = 0; step < 40; ++step) {
		for (int n = 0; n < 60; ++n) {
			const int i = dice.Roll(int(bodies.size()));
			if (bodies[i].there)
				put(bodies[i], false);
			else
				place(bodies[i], i);
		}
		for (int n = 0; n < 1500; ++n) {
			const bool big = dice.Roll(4) == 0;
			CUnit unit({dice.In(-20.0f, MAP * 8 + 20.0f), 0.0f, dice.In(-20.0f, MAP * 8 + 20.0f)}, &defs[big], n);
			unit.unitDef = &sizes[big];
			CSupComGroundMoveType move;
			move.owner = &unit;
			crowdFast = 256;
			const bool none = move.NoStructureNear(unit.pos, LOOK);
			tally.none += none;
			const float angle = dice.In(0.0f, 6.28f);
			for (float d = SQUARE_SIZE; d <= LOOK; d += SQUARE_SIZE) {
				const float3 p = unit.pos + float3(std::cos(angle), 0.0f, std::sin(angle)) * d;
				float3 at, dir, plainAt, plainDir;
				float depth = 0.0f, plainDepth = 0.0f;
				crowdFast = 256;
				const bool found = move.StructureGapAt(p, at, dir, depth);
				crowdFast = 0;
				KT1::Core::Move::matchSpeed.pathProbe = 0;   // every square read, the field not asked
				const bool plain = move.StructureGapAt(p, plainAt, plainDir, plainDepth);
				KT1::Core::Move::matchSpeed.pathProbe = pathProbe;
				++tally.asked;
				tally.gaps += plain;
				tally.missed += none && plain;
				tally.different += found != plain || (plain && (at.x != plainAt.x || at.z != plainAt.z || dir.x != plainDir.x || dir.z != plainDir.z || depth != plainDepth));
			}
		}
	}
	crowdFast = 2 + 64;
	KT1::field.Reset();
	return tally;
}

}

TEST_CASE("KT1 crowd: the look for a gap between structures by the field's squares finds what the plain one finds")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const StructureTally tally = RunStructures(seed, true);
		CAPTURE(tally.asked, tally.gaps, tally.none);
		CHECK(tally.different == 0);
		CHECK(tally.missed == 0);
		CHECK(tally.gaps > 5000);
		CHECK(tally.none > 10000);
	}
}

TEST_CASE("KT1 crowd: the comparison sees structures the field was not told of")
{
	const StructureTally tally = RunStructures(1, false);
	CHECK(tally.missed > 1000);
}

namespace raised {
	namespace SupComHeightStamp { static void Touch(int) {} }
	struct CReadMap {
		std::vector<float> heights = std::vector<float>(64 * 64, 10.0f);
		std::vector<float>* heightMapSyncedPtr = &heights;
		struct { float x = 0.0f, y = 10.0f; } currHeightBounds, tempHeightBounds;
		float SetHeightValue(float& height, int, float h, int add) { return height = height * add + h; }
		float SetHeight(const int idx, const float h, const int add = 0);
	};
	#include "CrowdSetHeight.inc"
}

TEST_CASE("KT1 crowd: a written height is seen at once by every thread's copy of the closed ground")
{
	using namespace KT1::Core::Move;
	raised::CReadMap map;
	const auto open = [&](OpenGround& copy) {
		return copy.Open(0, 8, 8, 15, 15, 64, 64, terrainVersion, [&](int x, int z) { return map.heights[z * 64 + x] < 0.0f; });
	};
	OpenGround asked, fresh;   // two threads: one has looked here before the change, one has not
	REQUIRE(open(asked));
	map.SetHeight(10 * 64 + 10, -30.0f);
	CHECK_FALSE(open(fresh));
	CHECK_FALSE(open(asked));
	map.SetHeight(10 * 64 + 10, 40.0f, 1);
	CHECK(open(fresh));
	CHECK(open(asked));
	const auto before = terrainVersion;
	map.SetHeight(10 * 64 + 10, 10.0f);   // the height it has: nothing to read again
	CHECK(terrainVersion == before);
}
