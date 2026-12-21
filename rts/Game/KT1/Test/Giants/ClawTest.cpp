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

KT1_CASE("GIANTS-CLAW-CRUSH", "a held unit is hurt only at the arm, hidden only during the pull, and dropped below the floor") {
	ClawHold hold;
	hold.Start(100, 160);
	float health = 700;
	int hits = 0, firstHit = -1, lastHit = -1, dropped = -1, arrived = -1;
	for (int frame = 101; frame < 400 && dropped < 0; ++frame) {
		const bool pulling = hold.stage == ClawStage::Pull;
		KT1_CHECK_EQ(hold.Hidden(), pulling);
		const ClawAct act = hold.Step(frame, 80, 30, health, 241, 33);
		if (arrived < 0 && hold.stage == ClawStage::Crush) arrived = frame;
		if (act == ClawAct::Hurt) {
			KT1_CHECK_EQ(hold.left, 0.0f);
			if (firstHit < 0) firstHit = frame; else KT1_CHECK_EQ(frame - lastHit, 33);
			lastHit = frame;
			health -= 240;
			++hits;
		}
		if (act == ClawAct::Drop) dropped = frame;
	}
	KT1_CHECK(arrived >= 163 && arrived <= 164);   // out for 3 frames, then 160 elmos at 80 a second
	KT1_CHECK_EQ(firstHit, arrived + 3);
	KT1_CHECK_EQ(hits, 2);                         // 700, 460, 220: below 241
	KT1_CHECK_EQ(dropped, lastHit + 33);
}

KT1_CASE("GIANTS-CLAW-WEAK", "a unit already below the floor is brought in and dropped without a hit; one at the floor is hit") {
	for (const float health : {240.0f, 241.0f}) {
		ClawHold hold;
		hold.Start(0, 8);
		ClawAct act = ClawAct::None;
		for (int frame = 1; frame < 100 && act == ClawAct::None; ++frame) act = hold.Step(frame, 128, 30, health, 241, 33);
		KT1_CHECK(act == (health < 241 ? ClawAct::Drop : ClawAct::Hurt));
	}
}
