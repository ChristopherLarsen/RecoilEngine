/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Giants/Claw.h (port 13-028), engine-free: the tractor claw's reach and pull are in elmos.

#include <cmath>

#include <iterator>
#include <set>

#include "../KT1Test.h"

#include "Game/KT1/Core/Giants/Claw.h"

using namespace KT1::Core::Giants;

KT1_CASE("V19-EYE-LETS-GO", "a clawed giant's other weapon takes no unit an arm holds (UAL0401_Script.lua:30-44); the arms keep theirs") {
	KT1_CHECK(LetsGoOfHeld(true, true, 0));
	KT1_CHECK(!LetsGoOfHeld(true, true, 1) && !LetsGoOfHeld(true, true, 2));
	KT1_CHECK(!LetsGoOfHeld(false, true, 0) && !LetsGoOfHeld(true, false, 0));
}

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
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ClawHold hold;
	hold.Start(100, 160);
	float health = 700;
	int hits = 0, firstHit = -1, lastHit = -1, dropped = -1, arrived = -1;
	for (int frame = 101; frame < 400 && dropped < 0; ++frame) {
		const bool pulling = hold.stage == ClawStage::Pull;
		KT1_CHECK_EQ(hold.Hidden(), pulling);
		const ClawAct act = hold.Step(frame, 80, 30, health, 241, ClawSteps(CLAW_HURT_TICKS));
		if (arrived < 0 && hold.stage == ClawStage::Crush) arrived = frame;
		if (act == ClawAct::Hurt) {
			KT1_CHECK_EQ(hold.left, 0.0f);
			if (firstHit < 0) firstHit = frame; else KT1_CHECK_EQ(frame - lastHit, 30);
			lastHit = frame;
			health -= 240;
			++hits;
		}
		if (act == ClawAct::Drop) dropped = frame;
	}
	KT1_CHECK_EQ(ClawSteps(CLAW_HURT_TICKS), 30);             // 10 of the original's ticks: one hit a second
	KT1_CHECK(arrived >= 163 && arrived <= 164);   // out for 3 frames, then 160 elmos at 80 a second
	KT1_CHECK_EQ(firstHit, arrived + 3);
	KT1_CHECK_EQ(hits, 2);                         // 700, 460, 220: below 241
	KT1_CHECK_EQ(dropped, lastHit + 30);
}

KT1_CASE("GIANTS-CLAW-TWO-ARMS", "each arm holds a unit of its own; the one that fires at a held unit rests 5 ticks, then takes another") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK_EQ(std::size(CLAW_SLOTS), size_t(2));
	KT1_CHECK_EQ(ClawSteps(CLAW_REST_TICKS), 15);
	// both weapons put unit 3 (tier 3) first; it is no target while it is pulled in, so the second arm's weapon goes on to unit 1
	std::set<int> held;
	int target[2] = {-1, -1}, nextGrab[2] = {0, 0}, took[2] = {-1, -1}, refused = 0;
	ClawHold hold[2];
	for (int frame = 100; frame < 200; ++frame) {
		const bool hidden = (target[0] == 3 && hold[0].Hidden()) || (target[1] == 3 && hold[1].Hidden());
		const int picked = hidden ? 1 : 3;
		for (int arm = 0; arm < 2; ++arm) {
			if (target[arm] >= 0) { hold[arm].Step(frame, 80, 30, 5000, 241, ClawSteps(CLAW_HURT_TICKS)); continue; }
			const ClawGrab grab = ClawTry(frame % 3 == 1, held.count(picked) == 0, frame, nextGrab[arm]);
			if (grab == ClawGrab::Refuse) { ++refused; KT1_CHECK_EQ(nextGrab[arm], frame + 15); }
			if (grab != ClawGrab::Take) continue;
			target[arm] = picked; took[arm] = frame; held.insert(picked);
			hold[arm].Start(frame, 160);
		}
	}
	KT1_CHECK_EQ(target[0], 3);
	KT1_CHECK_EQ(target[1], 1);
	KT1_CHECK_EQ(refused, 1);
	KT1_CHECK_EQ(took[1] - took[0], 15);
	KT1_CHECK(hold[0].Attached() && hold[1].Attached());   // both held at once
}

KT1_CASE("GIANTS-CLAW-WEAK", "a unit already below the floor is brought in and dropped without a hit; one at the floor is hit") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	for (const float health : {240.0f, 241.0f}) {
		ClawHold hold;
		hold.Start(0, 8);
		ClawAct act = ClawAct::None;
		for (int frame = 1; frame < 100 && act == ClawAct::None; ++frame) act = hold.Step(frame, 128, 30, health, 241, ClawSteps(CLAW_HURT_TICKS));
		KT1_CHECK(act == (health < 241 ? ClawAct::Drop : ClawAct::Hurt));
	}
}

KT1_RATE_CASE("GIANTS-CLAW-RATE", "RR-27: the reach out, the pull, the hits and the rest take the same time whatever the steps a second") {
	const int sps = testCase.StepsPerSecond();
	ClawHold hold;
	hold.Start(0, 160);
	int arrived = -1, first = -1, second = -1;
	for (int f = 1; f < 10 * sps && second < 0; ++f) {
		const ClawAct act = hold.Step(f, 80, sps, 5000, 241, ClawSteps(CLAW_HURT_TICKS));
		if (arrived < 0 && hold.stage == ClawStage::Crush) arrived = f;
		if (act == ClawAct::Hurt) (first < 0 ? first : second) = f;
	}
	KT1_CHECK(std::fabs(static_cast<float>(arrived) / sps - 2.1f) < 0.11f);   // a tick out, 160 elmos at 80 a second
	KT1_CHECK_EQ((first - arrived) * 10, sps);
	KT1_CHECK_EQ(second - first, sps);
	KT1_CHECK(ClawHurtSteps(30) == sps && ClawHurtSteps(0) == sps && ClawHurtSteps(60) == 2 * sps);   // the def's count is of 30 a second
	int nextGrab = 0;
	KT1_CHECK(ClawTry(true, false, 0, nextGrab) == ClawGrab::Refuse && nextGrab * 2 == sps);
}
