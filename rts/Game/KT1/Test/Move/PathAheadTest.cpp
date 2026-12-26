/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/PathAhead.h"
#include <cmath>
#include <vector>

using namespace KT1::Core::Move;

KT1_CASE("PATHAHEAD-STANDS-AT", "PTH-008-E2: a path point is where the footprint stands on its squares: it keeps clear of the squares beside them") {
	for (int size = 1; size <= 6; ++size) {
		const int first = 196 - size / 2;   // the squares the planner tests for square 196
		KT1_CHECK_EQ(StandsAt(196, size) - size * 0.5f, float(first));
		KT1_CHECK_EQ(StandsAt(196, size) + size * 0.5f, float(first + size));
	}
}

KT1_CASE("PATHAHEAD-FARTHEST", "the farthest path point in reach is taken, a nearer one behind a wall, none when all are shut") {
	const auto two = [](int) { return 2.0f; };
	int asked = 0;
	const auto open = [&](int) { asked++; return true; };
	KT1_CHECK(FarthestAhead(3, 200, two, open) == 199);
	KT1_CHECK(asked == 1);
	KT1_CHECK(FarthestAhead(199, 200, two, open) == 199);
	KT1_CHECK(FarthestAhead(200, 200, two, open) == -1);
	KT1_CHECK(FarthestAhead(-1, 200, two, open) == -1);

	// a wall after point w: the farthest in reach is taken, not one short of it
	for (int w = 0; w < 200; w++) {
		asked = 0;
		const int got = FarthestAhead(0, 200, two, [&](int i) { asked++; return i <= w; });
		KT1_CHECK_EQ(got, w);
		KT1_CHECK(asked <= 30);
	}
	KT1_CHECK(FarthestAhead(0, 200, two, [](int) { return false; }) == -1);

	// out of sight for a stretch and in sight again further on: the further one
	KT1_CHECK(FarthestAhead(0, 50, two, [](int i) { return i < 5 || i > 45; }) == 49);
}

KT1_CASE("PATHAHEAD-BEHIND", "a point beside or behind the unit is left once the next is no farther and in reach; never past a shut one") {
	// ten points 2 apart along a line, the unit at x
	const auto from = [](float x, int shut) {
		return LeaveBehind(0, 10, [x](int i) { return std::fabs(2.0f * i - x); }, [shut](int i) { return i != shut; });
	};
	KT1_CHECK_EQ(from(0.0f, -1), 0);
	KT1_CHECK_EQ(from(0.9f, -1), 0);
	KT1_CHECK_EQ(from(1.0f, -1), 1);     // as near: the next one
	KT1_CHECK_EQ(from(7.5f, -1), 4);
	KT1_CHECK_EQ(from(7.5f, 3), 2);      // the next is shut: it stays
	KT1_CHECK_EQ(from(50.0f, -1), 9);
	KT1_CHECK_EQ(LeaveBehind(-1, 10, [](int) { return 0.0f; }, [](int) { return true; }), -1);
}

KT1_CASE("PATHAHEAD-AGAIN", "chosen again at half the way; the stretch looked at") {
	KT1_CHECK(!ChooseAgain(51.0f, 100.0f));
	KT1_CHECK(ChooseAgain(50.0f, 100.0f));
	KT1_CHECK(AheadProbe(1.0f, 3.0f) == 12.0f);
	KT1_CHECK(AheadProbe(5.0f, 1.5f) == 20.0f);
}

KT1_CASE("PATHAHEAD-CELLS", "a line past a wall: squares that touch the wall are open, both squares a slanted step squeezes between are asked, a wall in the way shuts it") {
	// a wall from column 10 on, down to row 20; the footprint 2 squares
	const auto fits = [](int x, int z) { return x + 1 < 10 || z >= 20; };
	KT1_CHECK(CellsClear(0, 0, 8, 19, fits));        // to the last place beside the wall, slanted
	KT1_CHECK(CellsClear(8, 0, 8, 20, fits));        // along it
	KT1_CHECK(CellsClear(8, 20, 15, 20, fits));
	KT1_CHECK(!CellsClear(0, 0, 9, 19, fits));
	KT1_CHECK(!CellsClear(0, 0, 15, 20, fits));

	// a step across a corner: shut when either square beside it is, both ways and on both diagonals
	for (int side = 0; side < 2; side++) {
		const auto a = [side](int x, int z) { return !(x == 5 + side && z == 6 - side); };
		KT1_CHECK(!CellsClear(5, 5, 6, 6, a));
		KT1_CHECK(!CellsClear(6, 6, 5, 5, a));
		const auto b = [side](int x, int z) { return !(x == 5 + side && z == 5 + side); };
		KT1_CHECK(!CellsClear(5, 6, 6, 5, b));
		KT1_CHECK(!CellsClear(6, 5, 5, 6, b));
	}

	// each square once, in steps of one, from the first to the last, whichever way it runs
	for (int ex = -7; ex <= 7; ex++) {
		for (int ez = -7; ez <= 7; ez++) {
			int n = 0, lx = 0, lz = 0;
			KT1_CHECK(CellsAlong(0.1f, 0.9f, ex + 0.1f, ez + 0.9f, [&](int x, int z) {
				const bool next = (n == 0)? (x == 0 && z == 0): (std::abs(x - lx) + std::abs(z - lz) == 1);
				n++; lx = x; lz = z;
				return next;
			}));
			KT1_CHECK(lx == ex && lz == ez && n == 1 + std::abs(ex) + std::abs(ez));
		}
	}

	// PARITY: faf-re CAiPathNavigator.cpp:229-234 (lrintf), unit/core/Unit.cpp:360-372 (fistp): to the nearest, halfway to the even one
	KT1_CHECK_EQ(FootCell(166.0f, 4.0f), 164);
	KT1_CHECK_EQ(FootCell(165.995f, 4.0f), 164);
	KT1_CHECK_EQ(FootCell(165.4f, 4.0f), 163);
	KT1_CHECK_EQ(FootCell(165.5f, 4.0f), 164);
	KT1_CHECK_EQ(FootCell(166.5f, 4.0f), 164);
	KT1_CHECK_EQ(FootCell(166.9f, 4.0f), 165);
	KT1_CHECK_EQ(FootCell(0.4f, 1.0f), 0);
	KT1_CHECK_EQ(FootCell(0.5f, 4.0f), -2);
}

KT1_CASE("PATHAHEAD-DRIVEN", "the way looked along is the line driven, then the path from its end on: who stands beside the line is not on it, who stands on it is") {
	struct P { float x, z; };
	const auto distSq = [](const P& a, const P& b) { return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z); };
	// a bent path cut straight to its fourth point
	std::vector<P> way = {{2, 2}, {4, 4}, {6, 4}, {8, 0}, {10, 0}};
	DrivenRoute(way, P{8, 0}, distSq);
	KT1_CHECK(way.size() == 2 && way[0].x == 8 && way[0].z == 0 && way[1].x == 10);

	// the path's end is a square's middle, the target the goal's exact place: nothing is left beyond it
	way = {{2, 0}, {4, 0}, {6, 0}};
	DrivenRoute(way, P{6.3f, 0.2f}, distSq);
	KT1_CHECK(way.size() == 1 && way[0].x == 6.3f && way[0].z == 0.2f);

	// the engine's two points can be the same one: neither is gone back to
	way = {{4, 0}, {4, 0}, {6, 0}};
	DrivenRoute(way, P{4, 0}, distSq);
	KT1_CHECK(way.size() == 2 && way[0].x == 4 && way[1].x == 6);

	way.clear();
	DrivenRoute(way, P{3, 1}, distSq);
	KT1_CHECK(way.size() == 1 && way[0].x == 3);
}

KT1_CASE("PATHAHEAD-SPREAD", "each unit has one step of the original's tick to choose at, at most two steps on, and a tick's steps share the units evenly") {
	constexpr int TICK = 3;   // 30 steps a second, 10 ticks
	int at[TICK] = {};
	for (int id = 0; id < 3000; id++) {
		int step = 1000;
		while (!ChooseThisStep(step, id, TICK)) step++;
		KT1_CHECK(step - 1000 < TICK);
		KT1_CHECK(ChooseThisStep(step + 21, id, TICK));   // the look each 7th tick stays on the unit's step
		at[step - 1000]++;
	}
	for (const int n : at) KT1_CHECK_EQ(n, 1000);
}

KT1_CASE("PATHAHEAD-SHUT", "a structure on the way ahead is seen as far as the unit looks, and planned round at most once a second") {
	const auto two = [](int) { return 2.0f; };   // points 2 squares apart, the first 2 ahead
	KT1_CHECK_EQ(ShutAhead(10, 13.6f, two, [](int i) { return i >= 5; }), 5);    // 12 squares on
	KT1_CHECK_EQ(ShutAhead(10, 13.6f, two, [](int i) { return i >= 6; }), -1);   // 14: not yet
	KT1_CHECK_EQ(ShutAhead(10, 13.6f, two, [](int) { return false; }), -1);
	KT1_CHECK_EQ(ShutAhead(0, 13.6f, two, [](int) { return true; }), -1);
	KT1_CHECK(PlansAgainAt(100, -1, 30) && PlansAgainAt(130, 100, 30) && !PlansAgainAt(129, 100, 30));
}
