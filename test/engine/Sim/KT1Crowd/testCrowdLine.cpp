/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The straight path's looks (KT1CrowdFast 16 and Core/Move/PathAhead.h): a line that reads each square once is open or shut as
// one that reads every square at every sample, over slopes, slow ground, water, map edges and objects that block at some heights
// only; and an order to many units has each choose its point within the original's tick, the point it would have chosen at once.
// The functions are SupComGroundMoveType.cpp's own, cut from it at build time; the ground, the objects and the paths are made up.
// Not covered: the crowd look at the end of LineOpen (SupComCrowdLine, off by default).

#include "CrowdShim.h"

#include "Game/KT1/Core/Move/LineSquares.h"
#include "Game/KT1/Core/Move/PathAhead.h"
#include "Game/KT1/Core/Move/ShipDepth.h"
#include "Game/KT1/Core/Move/SteerNow.h" // the cut SmoothedWaypoint asks PathPending
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"

#include <catch_amalgamated.hpp>

#include <limits>

namespace {

constexpr int MAP = 256;
constexpr int GAME_SPEED = 30;
constexpr float FOOTPRINT_SIDE_EPS = 0.01f;
constexpr float SMOOTH_CLEARANCE = 8.0f;
constexpr int SMOOTH_LINE_FRAMES = 7 * GAME_SPEED / 10, SMOOTH_RECHECK_FRAMES = 8, TICK_STEPS = GAME_SPEED / 10;

struct {
	int mapx = MAP, mapy = MAP, mapxm1 = MAP - 1, mapym1 = MAP - 1;
} mapDims;

struct MoveDef { int xsize, zsize; };
struct CUnit { float3 pos; const MoveDef* moveDef; int id; };

// 0 none; 1 blocks; 2 blocks only while the box's middle lies under water; 3 never blocks
std::vector<float> speedMod(MAP * MAP, 1.0f);
std::vector<char> object(MAP * MAP), water(MAP * MAP);
long reads = 0;

struct { struct Cell { int n; size_t size() const { return n; } }; Cell GetCellUnsafeConst(int i) const { ++reads; return {object[i] != 0}; } } groundBlockingObjectMap;

namespace MoveTypes {
	struct CheckCollisionQuery {
		bool wet = false;
		explicit CheckCollisionQuery(const CUnit*) {}
		void UpdateElevationForPos(const int2& p) { wet = water[p.y * MAP + p.x]; }
	};
}

struct CMoveMath {
	static constexpr int BLOCK_STRUCTURE = 8;
	static float GetPosSpeedMod(const MoveDef&, unsigned x, unsigned z) { ++reads; return (x < MAP && z < MAP) ? speedMod[z * MAP + x] : 0.0f; }
	static float GetPathSpeedMod(const MoveDef& md, const float3& p) {
		const int x = int(p.x / SQUARE_SIZE), z = int(p.z / SQUARE_SIZE), h = md.xsize / 2;
		const float centre = GetPosSpeedMod(md, x, z);
		for (int sz = std::max(z - h, 0); sz <= std::min(z + h, MAP - 1); ++sz)
			for (int sx = std::max(x - h, 0); sx <= std::min(x + h, MAP - 1); ++sx)
				if (GetPosSpeedMod(md, sx, sz) == 0.0f) return 0.0f;
		return centre;
	}
	static int RangeIsBlocked(int x0, int x1, int z0, int z1, const MoveTypes::CheckCollisionQuery* q, int) {
		for (int z = std::max(z0, 0); z <= std::min(z1, MAP - 1); ++z) {
			for (int x = std::max(x0, 0); x <= std::min(x1, MAP - 1); ++x) {
				++reads;
				const char o = object[z * MAP + x];
				if (o == 1 || (o == 2 && q->wet)) return BLOCK_STRUCTURE;
			}
		}
		return 0;
	}
	static int IsBlockedStructure(const MoveDef& md, int x, int z, const CUnit* u, int thread) {
		MoveTypes::CheckCollisionQuery q(u);
		q.UpdateElevationForPos({x, z});
		return RangeIsBlocked(x - md.xsize / 2, x + md.xsize / 2, z - md.zsize / 2, z + md.zsize / 2, &q, thread);
	}
	static bool SupComCrowdLineOn() { return false; }
	static int SupComStandingNearLine(const CUnit*, const float3&, const float3&, float, int) { return 0; }
};
float CrowdHalfWidth(const CUnit*) { return 8.0f; }
struct ThreadPool { static int GetThreadNum() { return 0; } };

struct { int frameNum = 0; } globalSynced;
auto* gs = &globalSynced;

bool YieldLog() { return false; }
constexpr bool yieldLogSquares = false;
bool StructEscapeOn() { return true; }
bool PathSmoothOn() { return true; }
int crowdFast = 59;
int CrowdFast() { return crowdFast; }

std::vector<float3> thePath;
struct { void GetPathWayPoints(unsigned, std::vector<float3>& p, std::vector<int>&) const { p = thePath; } } thePathManager;
auto* pathManager = &thePathManager;

struct CSupComGroundMoveType {
	CUnit* owner = nullptr;
	float footprintX = 0.0f, footprintZ = 0.0f, maxSpeed = 1.0f, goalRadius = 0.0f, extraRadius = 0.0f, wpDip = 0.0f, smoothReach = 0.0f;
	float3 flatFrontDir, goalPos, smoothTarget, smoothNext, smoothGoal;
	unsigned pathID = 0, nextPathId = 0, smoothPathID = 0;
	int wpDipFrames = 0, gqKey = -1, smoothFrame = -1, skipped = 0;
	std::vector<float3> smoothPts;
	void TriggerSkipWayPoint() { ++skipped; }
	bool FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const;
	bool SquaresImpassable(const KT1::Core::Move::SquareBox& box) const;
	bool FootprintFitsAt(const float3& pos, KT1::Core::Move::FootSeen* seen = nullptr) const;
#include "CrowdLineFits.inc"
	bool LineHeld(const float3&, const float3&) const { return false; }   // no plan round a standing unit here (rr-013)
	bool LineOpen(const float3& a, const float3& b, float room) const;
	bool CellsOpen(const float3& a, const float3& b) const;
	bool StraightAtGoal(const float3& opos) const;
	float3 SmoothedWaypoint(const float3& cwp, const float3& opos);
};

#include "CrowdLine.inc"

const MoveDef defs[3] = {{1, 1}, {2, 2}, {3, 3}};

struct Tally { int asked = 0, open = 0, different = 0; long plain = 0, once = 0; };

Tally Run(unsigned seed) {
	Dice dice(seed);
	Tally t;
	for (int map = 0; map < 60; ++map) {
		const float steep = dice.In(0.0f, 0.004f), slow = dice.In(0.0f, 0.004f), built = dice.In(0.0f, 0.02f);
		for (int i = 0; i < MAP * MAP; ++i) {
			const float r = dice.In(0.0f, 1.0f);
			speedMod[i] = r < steep ? 0.0f : r < steep + slow ? 0.6f : 1.0f;
			object[i] = dice.In(0.0f, 1.0f) < built ? char(1 + (dice.Roll(12) != 0) + (dice.Roll(3) == 0)) : 0;
			water[i] = (i / 8 + i / (MAP * 8)) % 5 == 0;
		}
		for (int n = 0; n < 500; ++n) {
			CUnit u{{dice.In(0.0f, MAP * 8.0f), 0.0f, dice.In(0.0f, MAP * 8.0f)}, &defs[dice.Roll(3)], n};
			CSupComGroundMoveType m;
			m.owner = &u;
			m.footprintX = dice.In(4.0f, 34.0f);
			m.footprintZ = dice.Roll(2) ? m.footprintX : dice.In(4.0f, 34.0f);
			const float turn = dice.In(0.0f, 6.28f), way = dice.In(0.0f, 6.28f), length = dice.In(1.0f, dice.Roll(2) ? 120.0f : 900.0f);
			m.flatFrontDir = {std::cos(turn), 0.0f, std::sin(turn)};
			float3 to = u.pos + float3(std::cos(way), 0.0f, std::sin(way)) * length;
			if (dice.Roll(8) == 0) to.z = u.pos.z;   // along the grid
			const float room = dice.Roll(4) == 0 ? 0.0f : dice.In(3.0f, 5.0f);
			crowdFast = 59 & ~16; reads = 0;
			const bool plain = m.LineOpen(u.pos, to, room);
			t.plain += reads; crowdFast = 59; reads = 0;
			const bool once = m.LineOpen(u.pos, to, room);
			t.once += reads;
			++t.asked; t.open += plain; t.different += once != plain;
		}
	}
	return t;
}

}

TEST_CASE("KT1 line: each square read once answers as each square read at every sample")
{
	for (const unsigned seed: {1u, 2u, 3u}) {
		const Tally t = Run(seed);
		INFO("open " << t.open << " of " << t.asked << ", reads " << t.plain << " and " << t.once);
		CHECK(t.different == 0);
		CHECK(t.open > 3000);
		CHECK(t.asked - t.open > 3000);
		CHECK(t.once * 3 < t.plain);
	}
}

TEST_CASE("KT1 line: an order to many units is chosen for within the original's tick, a third of them a step")
{
	std::fill(speedMod.begin(), speedMod.end(), 1.0f);
	std::fill(object.begin(), object.end(), 0);
	thePath.clear();
	for (int i = 1; i <= 100; ++i) thePath.push_back({100.0f + i * 16.0f, 0.0f, 1000.0f});
	const float3 goal = thePath.back(), cwp = thePath.front();
	constexpr int UNITS = 300;
	std::vector<CUnit> units;
	std::vector<CSupComGroundMoveType> moves(UNITS);
	for (int i = 0; i < UNITS; ++i) units.push_back({{100.0f, 0.0f, 1000.0f}, &defs[0], i});
	const auto order = [&](const float3& to) {
		thePath.back() = to;
		for (int i = 0; i < UNITS; ++i) {
			CSupComGroundMoveType& m = moves[i];
			m.owner = &units[i];
			m.footprintX = m.footprintZ = 8.8f;
			m.flatFrontDir = {1.0f, 0.0f, 0.0f};
			m.goalPos = to;
			m.pathID++;
			m.smoothPathID = 0;   // ResetForNewOrder
			m.smoothFrame = -1;
		}
	};
	// how many come to their point at each step, and whether it is the goal; until then the engine's waypoint
	const auto chosen = [&](int step) {
		gs->frameNum = 1000 + step;
		int n = 0;
		for (CSupComGroundMoveType& m: moves) {
			const bool before = m.smoothPathID == m.pathID;
			const float3 at = m.SmoothedWaypoint(cwp, m.owner->pos);
			const bool now = m.smoothPathID == m.pathID;
			CHECK((now ? at.x == m.goalPos.x : at.x == cwp.x));
			n += now && !before;
		}
		return n;
	};
	order(goal);
	for (const int step: {0, 1, 2}) CHECK(chosen(step) == UNITS / 3);
	CHECK(chosen(3) == 0);

	// the same goal but for a few elmos, as a target followed gives: at once
	order(goal - float3(10.0f, 0.0f, 0.0f));
	CHECK(chosen(4) == UNITS);

	// elsewhere, while the path of the order before is still in use: the choice on the old path and on the new one are both spread
	order(goal - float3(200.0f, 0.0f, 0.0f));
	for (CSupComGroundMoveType& m: moves) m.nextPathId = m.pathID + 1;
	for (const int step: {5, 6, 7}) CHECK(chosen(step) == UNITS / 3);
	for (CSupComGroundMoveType& m: moves) { m.pathID = m.nextPathId; m.nextPathId = 0; }
	for (const int step: {8, 9, 10}) CHECK(chosen(step) == UNITS / 3);
	CHECK(chosen(11) == 0);
}
