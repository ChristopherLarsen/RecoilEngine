/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/AirMove/HeightBlocks.h, engine-free: the ground an aircraft measures its height from (parity row MO8).

#include "../KT1Test.h"

#include <cmath>
#include <vector>

#include "Game/KT1/Core/AirMove/HeightBlocks.h"

using namespace KT1::Core::AirMove;

KT1_CASE("AIR-GROUND-BLOCK-STEP", "the block's side is the power of two above half the look-ahead, at least 2 (STIMap.cpp:3066-3112)") {
	KT1_CHECK_EQ(BlockStep(0.5f, 9), 0);      // at the goal: the point itself
	KT1_CHECK_EQ(BlockStep(1.5f, 9), 1);
	KT1_CHECK_EQ(BlockStep(40.0f, 9), 5);     // 20: 32 squares
	KT1_CHECK_EQ(BlockStep(75.0f, 9), 6);     // 38: 64 squares
	KT1_CHECK_EQ(BlockStep(75.0f, 4), 4);     // a small map
}

KT1_CASE("AIR-GROUND-BLOCK-MAX", "a hill counts in its whole block and in no other; a change of the ground reaches every size") {
	constexpr int W = 24, H = 16;
	std::vector<float> corners((W + 1) * (H + 1), 2.0f);
	HeightBlocks b;
	b.Reset(W, H);
	KT1_CHECK_EQ(b.Most(), 4);
	b.Refresh(corners.data(), 0, 0, W, H);
	KT1_CHECK_EQ(b.Max(4, 23, 15), 2.0f);
	corners[5 * (W + 1) + 6] = 30.0f;
	b.Refresh(corners.data(), 6, 5, 6, 5);
	KT1_CHECK_EQ(b.Max(1, 6, 5), 30.0f);
	KT1_CHECK_EQ(b.Max(1, 5, 5), 30.0f);      // the corner belongs to the block beside it too
	KT1_CHECK_EQ(b.Max(1, 9, 5), 2.0f);
	KT1_CHECK_EQ(b.Max(3, 0, 0), 30.0f);
	KT1_CHECK_EQ(b.Max(3, 8, 0), 2.0f);
	KT1_CHECK_EQ(b.Max(4, 15, 15), 30.0f);
	KT1_CHECK_EQ(b.Max(4, 16, 0), 2.0f);      // the narrow blocks at the map's edge
	corners[5 * (W + 1) + 6] = 2.0f;
	b.Refresh(corners.data(), 6, 5, 6, 5);
	KT1_CHECK_EQ(b.Max(4, 0, 0), 2.0f);
}

KT1_CASE("AIR-GROUND-FOLLOW", "up at the climb rate, down at half of it, never past the block's height (CUnitMotion.cpp:4038-4044)") {
	KT1_CHECK_EQ(FollowGround(0.0f, 10.0f, 1.0f), 1.0f);
	KT1_CHECK_EQ(FollowGround(9.5f, 10.0f, 1.0f), 10.0f);
	KT1_CHECK_EQ(FollowGround(10.0f, 0.0f, 1.0f), 9.5f);
	KT1_CHECK_EQ(FollowGround(0.0f, 0.0f, 1.0f), 0.0f);
}

KT1_CASE("AIR-GROUND-HILL-SPEED", "before ground too high to clear in a second a plane slows, at most to 0.04 of its speed (CUnitMotion.cpp:4025-4035)") {
	KT1_CHECK_EQ(HillSpeedShare(75.0f, 10.0f, 10.0f, 14.0f, 7.0f), 1.0f);   // below it
	KT1_CHECK_EQ(HillSpeedShare(75.0f, 21.0f, 21.0f, 14.0f, 7.0f), 1.0f);   // clears it within a second
	KT1_CHECK_EQ(HillSpeedShare(100.0f, 30.0f, 0.0f, 14.0f, 7.0f), 1.0f);   // the hill is not in the nearer block
	KT1_CHECK(std::fabs(HillSpeedShare(100.0f, 30.0f, 16.0f, 14.0f, 7.0f) - 0.36f) < 1e-5f); // (50 - (54 - 34)) / 50 = 0.6
	KT1_CHECK_EQ(HillSpeedShare(50.0f, 60.0f, 60.0f, 14.0f, 7.0f), SLOWEST * SLOWEST);
}
