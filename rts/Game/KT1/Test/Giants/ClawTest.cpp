/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Giants/Claw.h (port 13-028), engine-free: the tractor claw's reach and pull are in elmos.

#include "../KT1Test.h"

#include "Game/KT1/Core/Giants/Claw.h"

using namespace KT1::Core::Giants;

KT1_CASE("GIANTS-CLAW-UNITS", "the tractor claw reaches and pulls in elmos: 8 to each of the original's map units") {
	KT1_CHECK(ClawReaches(100.0f * 100.0f, CLAW_MIN, CLAW_RANGE));   // 12.5 map units: out of reach while 30 was read as elmos
	KT1_CHECK(ClawReaches(240.0f * 240.0f, CLAW_MIN, CLAW_RANGE));
	KT1_CHECK(!ClawReaches(241.0f * 241.0f, CLAW_MIN, CLAW_RANGE));
	KT1_CHECK(ClawReaches(16.0f * 16.0f, CLAW_MIN, CLAW_RANGE));
	KT1_CHECK(!ClawReaches(15.0f * 15.0f, CLAW_MIN, CLAW_RANGE));
	KT1_CHECK_EQ(ClawSpeed(1), 128.0f);
	KT1_CHECK_EQ(ClawSpeed(2), 104.0f);
	KT1_CHECK_EQ(ClawSpeed(3), 80.0f);
}

KT1_CASE("GIANTS-CLAW-PULL", "the pull speed is per second, and the last step ends at the giant") {
	float distance = 240, frames = 0;
	while (distance > 0 && frames < 1000) { distance -= ClawStep(120, distance, 30); ++frames; }
	KT1_CHECK_EQ(frames, 60.0f);   // 240 elmos at 120 a second: two seconds
	KT1_CHECK_EQ(ClawStep(120, 1.5f, 30), 1.5f);
}
