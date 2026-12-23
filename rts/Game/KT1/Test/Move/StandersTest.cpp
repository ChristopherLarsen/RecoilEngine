/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move Standers: a standing unit in a mover's way (PTH-002-I) and the count that ends a stuck move.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/Standers.h"

#include <cmath>

using namespace KT1::Core::Move;

KT1_CASE("PTH-002-I-STANDER", "PTH-002 R3a: one standing unit is gone round from a distance; switch off, only two or more") {
	KT1_CHECK_EQ(StandersGoneRound(false), 2);
	KT1_CHECK_EQ(StandersGoneRound(true), 1);
}

KT1_CASE("PTH-002-I-STUCK", "PTH-002-I: with the original's rule a unit that still moves is never stuck") {
	constexpr int limit = 6;
	// at rest against an obstacle: both rules reach the limit in six slow updates and stay there
	int oldRule = 0, rest = 0;
	for (int k = 0; k < 8; k++) {
		oldRule = NextStuckCount(oldRule, true, false, limit, false);
		rest = NextStuckCount(rest, true, false, limit, true);
		KT1_CHECK_EQ(oldRule, (k < limit) ? k + 1 : limit);
		KT1_CHECK_EQ(rest, oldRule);
	}
	// sliding round a unit with little headway: the old rule counts it as stuck, the original's does not
	oldRule = rest = 0;
	for (int k = 0; k < 8; k++) {
		oldRule = NextStuckCount(oldRule, true, true, limit, false);
		rest = NextStuckCount(rest, true, true, limit, true);
	}
	KT1_CHECK_EQ(oldRule, limit);
	KT1_CHECK_EQ(rest, 0);
	// five counts at rest, then one step: from the start again; the old rule only steps down
	KT1_CHECK_EQ(NextStuckCount(5, false, true, limit, true), 0);
	KT1_CHECK_EQ(NextStuckCount(5, false, true, limit, false), 4);
	KT1_CHECK_EQ(NextStuckCount(0, false, false, limit, true), 0);
}

// PTH-002-I in numbers: fixture pth_m1, 16 elmos square, 32 elmos a second; the stander 20 cells (320 elmos) ahead, the goal 20
// cells beyond it. The mover looks 128 elmos ahead, takes the way round and drives its corners.
KT1_CASE("PTH-002-I-ROUND", "PTH-002-I: one standing unit is gone round on one side, never touched, and the goal is reached") {
	constexpr float half = 8.0f, clear = 4.0f, look = 128.0f, step = 32.0f / 30.0f;
	constexpr float standU = 320.0f, goalU = 640.0f;
	for (const float offset: {0.0f, 3.0f, -3.0f}) { // the mover's start beside the line through the stander
		float u = 0.0f, v = offset;
		int stage = 0, side = 0, frames = 0;
		WayRound way = {};
		float wayV = 0.0f, wayU = 0.0f; // where the way round was taken
		float nearest = 1e9f;
		while (std::fabs(u - goalU) > 1.0f && frames < 30 * 30) {
			frames++;
			if (stage == 0 && standU - half - u <= look && standU + half > u) {
				way = RoundStanders(standU - half - u, standU + half - u, -half - v, half - v, half, clear, goalU - u);
				KT1_CHECK(way.shortOfGoal);
				side = way.first;
				wayU = u;
				wayV = v;
				stage = 1;
			}
			const float sideV = wayV + ((side > 0) ? way.rightV : way.leftV);
			const float aimU = (stage == 1) ? wayU + way.nearU : ((stage == 2) ? wayU + way.farU : goalU);
			const float aimV = (stage == 1 || stage == 2) ? sideV : offset;
			const float du = aimU - u, dv = aimV - v, d = std::sqrt(du * du + dv * dv);
			if ((stage == 1 || stage == 2) && d <= step) {
				u = aimU;
				v = aimV;
				stage++;
				continue;
			}
			if (d > 0.0f) {
				u += du / d * std::fmin(step, d);
				v += dv / d * std::fmin(step, d);
			}
			nearest = std::fmin(nearest, std::fmax(std::fabs(u - standU), std::fabs(v)));
		}
		KT1_CHECK(stage == 3);
		KT1_CHECK(std::fabs(u - goalU) <= 1.0f);
		KT1_CHECK(nearest >= 2.0f * half);          // the two footprints never meet
		KT1_CHECK(nearest <= 2.0f * half + clear + 0.01f); // and it passes close beside it (PTH-008 R1)
		KT1_CHECK(frames < 25 * 30);                // the case waits 30 s; straight on takes 20
		// PTH-008 R2: the side of the start offset; centred: the right
		KT1_CHECK_EQ(side, (offset < 0.0f) ? -1 : 1);
	}
}

KT1_CASE("PTH-002-I-ROUND-GOAL", "a standing unit at the goal or behind the mover is not gone round") {
	KT1_CHECK(RoundStanders(40.0f, 56.0f, -8.0f, 8.0f, 8.0f, 4.0f, 200.0f).shortOfGoal);
	KT1_CHECK(!RoundStanders(92.0f, 108.0f, -8.0f, 8.0f, 8.0f, 4.0f, 100.0f).shortOfGoal); // it stands on the goal
	KT1_CHECK(!RoundStanders(72.0f, 93.0f, -8.0f, 8.0f, 8.0f, 4.0f, 100.0f).shortOfGoal);  // the mover at rest would touch it
	KT1_CHECK(!RoundStanders(-20.0f, -4.0f, -8.0f, 8.0f, 8.0f, 4.0f, 100.0f).shortOfGoal);
	// already close: the way starts sideways from here, not behind
	KT1_CHECK_EQ(RoundStanders(9.0f, 25.0f, -8.0f, 8.0f, 8.0f, 4.0f, 200.0f).nearU, 0.0f);
}

KT1_CASE("PTH-002-I-ROUND-BEND", "on a way that bends the way round is judged up to the bend, not across it") {
	const bool seen[] = {true, true, false, true};
	const auto sees = [&](int i) { return seen[i]; };
	const auto all = [](int) { return true; };
	KT1_CHECK_EQ(FarthestSeen(4, sees, all), 1); // the point past the corner is not taken, nor any after it
	KT1_CHECK_EQ(FarthestSeen(4, sees, [](int i) { return i < 1; }), 0);
	KT1_CHECK_EQ(FarthestSeen(0, sees, all), -1);
	KT1_CHECK_EQ(FarthestSeen(4, [](int) { return false; }, all), -1);
}

KT1_RATE_CASE("PTH-002-RETURN-DELAY", "a unit that made way waits the original's 30 ticks, three seconds, before it goes back") {
	KT1_CHECK_EQ(YieldReturnSteps(testCase.StepsPerSecond()), 3 * testCase.StepsPerSecond());
}
