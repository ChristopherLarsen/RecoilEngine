/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/PathAhead.h"
#include <cmath>
#include <vector>

using namespace KT1::Core::Move;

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

KT1_CASE("PATHAHEAD-AGAIN", "chosen again at half the way; the stretch looked at; the room beside a slanted line") {
	KT1_CHECK(!ChooseAgain(51.0f, 100.0f));
	KT1_CHECK(ChooseAgain(50.0f, 100.0f));
	KT1_CHECK(AheadProbe(1.0f, 3.0f) == 12.0f);
	KT1_CHECK(AheadProbe(5.0f, 1.5f) == 20.0f);
	KT1_CHECK(LineRoom(0.0f, 9.0f, true) == 0.0f);
	KT1_CHECK(std::fabs(LineRoom(5.0f, 5.0f, false) - 0.4f * std::sqrt(2.0f)) < 1e-5f);
	KT1_CHECK(std::fabs(LineRoom(-3.0f, 4.0f, false) - 0.56f) < 1e-5f);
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
