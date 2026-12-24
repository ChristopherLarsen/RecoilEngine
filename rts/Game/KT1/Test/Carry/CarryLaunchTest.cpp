/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000124: where a stored aircraft leaves its carrier, and how fast.

#include <cmath>

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Carry/LaunchPose.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Carry;

KT1_CASE("CARRY-LAUNCH-POSE", "DS-000124: an aircraft leaves from the front of the deck, along the heading, at top speed") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const LaunchPose p = LaunchFrom(100, 200, 1, 0, 40, 5);
	KT1_CHECK(p.x == 140 && p.z == 200);
	KT1_CHECK(p.vx == 5 && p.vz == 0);
	KT1_CHECK(p.gx > p.x && p.gz == p.z);   // with no order it still flies clear, straight ahead
	const LaunchPose q = LaunchFrom(100, 200, 0, -1, 40, 5);
	KT1_CHECK(q.x == 100 && q.z == 160 && q.vz == -5 && q.gz < q.z);
}

KT1_RATE_CASE("CARRY-RATE", "RR-27: the clear flight is two seconds and the patrol's look every 0.7 s, whatever the steps a second") {
	const int sps = testCase.StepsPerSecond();
	const LaunchPose p = LaunchFrom(100, 200, 1, 0, 40, 150.0f / static_cast<float>(sps));   // 150 elmos a second
	KT1_CHECK(std::fabs(p.gx - p.x - 300.0f) < 0.01f);
	int looks = 0;
	for (int f = 1; f <= 7 * sps; ++f) looks += PatrolCheckDue(f, 0);
	KT1_CHECK_EQ(looks, 10);
}
