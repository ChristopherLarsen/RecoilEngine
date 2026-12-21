/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000124: where a stored aircraft leaves its carrier, and how fast.

#include "Game/KT1/Core/Carry/LaunchPose.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Carry;

KT1_CASE("CARRY-LAUNCH-POSE", "DS-000124: an aircraft leaves from the front of the deck, along the heading, at top speed") {
	constexpr LaunchPose p = LaunchFrom(100, 200, 1, 0, 40, 5);
	KT1_CHECK(p.x == 140 && p.z == 200);
	KT1_CHECK(p.vx == 5 && p.vz == 0);
	KT1_CHECK(p.gx > p.x && p.gz == p.z);   // with no order it still flies clear, straight ahead
	constexpr LaunchPose q = LaunchFrom(100, 200, 0, -1, 40, 5);
	KT1_CHECK(q.x == 100 && q.z == 160 && q.vz == -5 && q.gz < q.z);
}
