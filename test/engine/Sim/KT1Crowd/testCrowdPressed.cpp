/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost (KT1CrowdFast 2): a unit whose steps are refused steers by a remembered look at the ground, and goes where a fresh
// look sends it, while it stands, is pushed and turns, its point and class change, the terrain and the path bounds change, and
// structures come and go uncounted. The functions are SupComGroundMoveType.cpp's own, cut from it at build time; the ground and the
// structures are made up. Not covered: that the engine counts terrainVersion at every terrain change.

#include "CrowdShim.h"

#include "Game/KT1/Core/Move/LineSquares.h"
#include "Game/KT1/Core/Move/ShipDepth.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <catch_amalgamated.hpp>

namespace {

constexpr int MAP = 256;
constexpr float FOOTPRINT_SIDE_EPS = 0.01f;

struct {
	int mapx = MAP, mapy = MAP, mapxm1 = MAP - 1, mapym1 = MAP - 1;
} mapDims;

struct MoveDef { int xsize, zsize; float maxSlope; };
struct CUnit { float3 pos; const MoveDef* moveDef; int id; };

std::vector<float> slope(MAP * MAP);
std::vector<char> built(MAP * MAP);
long reads = 0;

struct CMoveMath {
	static float GetPosSpeedMod(const MoveDef& md, unsigned x, unsigned z) {
		++reads;
		return (x < MAP && z < MAP && slope[x + z * MAP] <= md.maxSlope) ? 1.0f : 0.0f;
	}
	static int IsBlockedStructure(const MoveDef&, int x, int z, const CUnit*, int) {
		return (x >= 0 && z >= 0 && x < MAP && z < MAP) ? built[x + z * MAP] : 0;
	}
};
struct ThreadPool { static int GetThreadNum() { return 0; } };

struct { int frameNum = 0; } globalSynced;
[[maybe_unused]] auto* gs = &globalSynced;

bool YieldLog() { return false; }
constexpr bool yieldLogSquares = false;
bool StructEscapeOn() { return true; }
bool StructCornerOn() { return true; }
int crowdFast = 59;
int CrowdFast() { return crowdFast; }

namespace SupComSimSwitch {
	struct Switch {
		const char* name;
		bool value;
		operator bool() const { return value; }
	};
}

struct CSupComGroundMoveType {
	CUnit* owner = nullptr;
	float footprintX = 0.0f, footprintZ = 0.0f;
	int scBlockedFrames = 1, scStructFrames = 0;
	float3 flatFrontDir;
	// the way in to a gap is asked by a unit whose steps are not refused; every one here is refused (scBlockedFrames 1)
	enum { Done, Active, Failed } progressState = Active;
	int gqKey = -1;
	unsigned int pathID = 0, smoothPathID = 0;
	float smoothReach = 0.0f;
	float3 WayInTo(const float3& fit, bool) const { return fit; }
	bool FootprintBlocked(const float3& pos) const;
	bool FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const;
	bool SquaresImpassable(const KT1::Core::Move::SquareBox& box) const;
	bool LineFits(const float3& a, const float3& b, bool structures = false, bool ground = true) const;
	float3 NearestFit(const float3& wp) const;
	float3 FitWaypoint(const float3& wp) const;
	float3 RoundCorner(const float3& fit, bool structures) const;
	float3 PressedWaypoint(const float3& wp, bool structures) const;
	std::array<float, 12> GroundInputs(const float3& wp) const;
#include "CrowdPressedMemo.inc"
	mutable PressedMemo pressedMemo;
};

#include "CrowdPressed.inc"

struct Tally { long asked = 0, straight = 0, round = 0, different = 0, plain = 0, kept = 0; };

// countTerrain false: the terrain changes and nobody counts it
Tally Run(unsigned seed, bool countTerrain) {
	constexpr int UNITS = 80, STEPS = 200;
	static const MoveDef defs[3] = {{1, 1, 0.5f}, {3, 3, 0.5f}, {1, 1, 0.95f}};
	auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	Dice dice(seed);
	Tally t;
	for (int i = 0; i < MAP * MAP; ++i) {
		slope[i] = dice.Roll(400) == 0 ? 0.9f : 0.1f;
		built[i] = dice.Roll(400) == 0;
	}
	++KT1::Core::Move::terrainVersion;
	bounds = {};

	std::vector<CUnit> units(UNITS);
	std::vector<CSupComGroundMoveType> moves(UNITS);
	std::vector<float3> points(UNITS);
	const auto point = [&](const float3& p) {
		const float way = dice.In(0.0f, 6.28f), length = dice.In(4.0f, dice.Roll(3) ? 150.0f : 1200.0f);
		return p + float3(std::cos(way), 0.0f, std::sin(way)) * length;
	};
	const auto turn = [&](CSupComGroundMoveType& m) {
		const float angle = dice.In(0.0f, 6.28f);
		m.flatFrontDir = {std::cos(angle), 0.0f, std::sin(angle)};
	};
	for (int i = 0; i < UNITS; ++i) {
		units[i] = {{dice.In(300.0f, 1700.0f), 0.0f, dice.In(300.0f, 1700.0f)}, &defs[dice.Roll(3)], i};
		moves[i].owner = &units[i];
		moves[i].footprintX = dice.In(5.0f, 24.0f);
		moves[i].footprintZ = dice.In(5.0f, 24.0f);
		turn(moves[i]);
		points[i] = point(units[i].pos);
	}
	for (int step = 0; step < STEPS; ++step) {
		if (step == 60) bounds = {true, 200, 200, 1800, 1800};
		if (step > 60 && step < 160 && step % 10 == 0) bounds.x1 = dice.In(1400.0f, 1900.0f);
		if (step == 160) bounds = {};
		if (step % 20 == 9) {
			for (int n = 0; n < 1000; ++n) slope[dice.Roll(MAP * MAP)] = dice.Roll(200) == 0 ? 0.9f : 0.1f;
			for (int n = 0; n < 60; ++n) slope[dice.Roll(MAP * MAP)] = 0.9f;
			if (countTerrain) ++KT1::Core::Move::terrainVersion;
		}
		for (int n = 0; n < 40; ++n) built[dice.Roll(MAP * MAP)] = dice.Roll(200) == 0;   // nothing counts these
		for (int i = 0; i < UNITS; ++i) {
			CSupComGroundMoveType& m = moves[i];
			if (dice.Roll(8) == 0) units[i].pos = units[i].pos + m.flatFrontDir * dice.In(0.1f, 1.5f);
			if (dice.Roll(30) == 0) units[i].pos.y += 1.0f;
			if (dice.Roll(30) == 0) units[i].pos.x += 6.0f;   // along one axis, as beside a wall
			if (dice.Roll(30) == 0) units[i].pos.z -= 6.0f;
			if (dice.Roll(20) == 0) turn(m);
			if (dice.Roll(40) == 0) points[i] = point(units[i].pos);
			if (dice.Roll(100) == 0) units[i].moveDef = &defs[dice.Roll(3)];
			if (dice.Roll(100) == 0) m.footprintX = dice.In(5.0f, 24.0f);
			if (dice.Roll(100) == 0) m.footprintZ = dice.In(5.0f, 24.0f);
			if (dice.Roll(15) == 0) m.scStructFrames ^= 1;
			crowdFast = 59 & ~2; reads = 0;
			const float3 fresh = m.FitWaypoint(points[i]);
			t.plain += reads; crowdFast = 59; reads = 0;
			const float3 kept = m.FitWaypoint(points[i]);
			t.kept += reads;
			++t.asked;
			t.straight += fresh.x == points[i].x && fresh.z == points[i].z;
			t.round += fresh.x != points[i].x || fresh.z != points[i].z;
			t.different += fresh.x != kept.x || fresh.y != kept.y || fresh.z != kept.z;
		}
	}
	bounds = {};
	return t;
}

}

TEST_CASE("KT1 crowd: a pressed unit steers where a fresh look at the ground sends it")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally t = Run(seed, true);
		INFO("straight " << t.straight << ", round " << t.round << ", reads " << t.plain << " and " << t.kept);
		CHECK(t.different == 0);
		CHECK(t.asked == 16000);
		CHECK(t.straight > 4000);
		CHECK(t.round > 1000);
		CHECK(t.kept * 5 < t.plain * 4);   // one unit in eight is pushed each step here, and one in two asks about structures too
	}
}

TEST_CASE("KT1 crowd: the comparison sees a terrain change that was not counted for a pressed unit")
{
	CHECK(Run(1, false).different > 20);
}
