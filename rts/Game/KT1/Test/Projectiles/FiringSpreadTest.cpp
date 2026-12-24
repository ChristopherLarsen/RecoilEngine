/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 firing randomness cases (port 06-021): which weapons get an angular spray, and the conversion.

#include "Game/KT1/Core/Projectiles/FiringSpread.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>
#include <vector>

namespace {
using namespace KT1::Core::Projectiles;
} // namespace

KT1_CASE("PRJ-FIRINGSPREAD-WHICH", "06-021: only a flat weapon with spread, no fixed radius and no stock spray") {
	KT1_CHECK(SpreadIsAngular(4.0f, false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(0.0f, false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, true, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, false, 5.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, false, 0.0f, 0.01f));
}

KT1_CASE("PRJ-FIRINGSPREAD-CONVERT", "06-021: spray = sin(deg) * sqrt(5); per-axis spread of the ball equals sin(deg)") {
	const float s = std::sin(4.0f * 3.14159265f / 180.0f);
	KT1_CHECK(std::fabs(SprayFromSpread(s) - s * 2.2360680f) < 1e-6f);
	KT1_CHECK(std::fabs(SprayFromSpread(s) / std::sqrt(5.0f) - s) < 1e-6f);
	KT1_CHECK_EQ(SprayFromSpread(-0.1f), 0.0f);
}

KT1_CASE("PRJ-FIRINGSPREAD-SIGMA", "CO3: the value goes through the spray and back to the stated angle, 0.0001 rad near") {
	for (const float deg : {0.1f, 1.0f, 3.0f}) {
		const float rad = deg * 3.14159265f / 180.0f;
		KT1_CHECK(std::fabs(SigmaFromSpray(SprayFromSpread(std::sin(rad))) - rad) < 1e-4f);
	}
}

KT1_CASE("PRJ-SALVOSTOP-LOSS", "06-111: only a marked launcher without a target cuts its salvo") {
	KT1_CHECK(SalvoStops(true, false));
	KT1_CHECK(!SalvoStops(true, true));
	KT1_CHECK(!SalvoStops(false, false));
}

KT1_CASE("PRJ-BEAM-LOSS", "WVFX-BEAM-001 v8 R5: a marked timed beam goes out once its gun has looked and found nobody") {
	KT1_CHECK(BeamGoesOut(true, false, false, false));
	KT1_CHECK(BeamGoesOut(true, true, true, false));     // a target that still plays its death
	KT1_CHECK(!BeamGoesOut(true, false, false, true));   // the gun has not looked yet
	KT1_CHECK(!BeamGoesOut(true, true, true, true));
	KT1_CHECK(!BeamGoesOut(true, true, false, false));   // the look handed it the next target
	KT1_CHECK(!BeamGoesOut(false, false, false, false));
}

// faf-re unit/tasks/CUnitAttackTargetTask.cpp:1005-1011 (SetDesiredTarget as the attack begins), 469-472 (Stop as it ends or is replaced)
KT1_CASE("PRJ-BEAM-ORDER", "WVFX-BEAM-001 v10 R5: an attack order that starts, stops, turns or is given again puts the beam out") {
	KT1_CHECK(OrderPutsBeamOut(true, true));             // turned, or the same order again
	KT1_CHECK(OrderPutsBeamOut(true, false));            // stopped, or its target is gone
	KT1_CHECK(OrderPutsBeamOut(false, true));            // a first order to a gun that fires by itself
	KT1_CHECK(!OrderPutsBeamOut(false, false));          // no order: the gun's own next look decides
}

KT1_CASE("PRJ-BEAM-ORDER-KIND", "WVFX-BEAM-001 v10 R5: the attacks of a patrol, an attack-move or a guard are orders, an idle unit's own is not") {
	KT1_CHECK(AttackIsOrder(true, true, 1));             // a player's attack
	KT1_CHECK(AttackIsOrder(true, false, 0));            // a target set without an order
	KT1_CHECK(AttackIsOrder(false, true, 3));            // attack, attack-move, patrol: a patrol's enemy
	KT1_CHECK(AttackIsOrder(false, true, 2));            // attack, guard: the enemy of the unit it guards
	KT1_CHECK(!AttackIsOrder(false, true, 1));           // the idle unit's own attack
	KT1_CHECK(!AttackIsOrder(false, false, 2));          // no attack in front
}

KT1_CASE("PRJ-AIM-NEW-TARGET", "a new target asks the aim script at once; the same target, or none, waits for the re-aim interval") {
	KT1_CHECK_EQ(AimKey(true, 42, false), 42);
	KT1_CHECK_EQ(AimKey(false, -1, true), kAimGround);
	KT1_CHECK_EQ(AimKey(false, -1, false), kAimNone);
	KT1_CHECK(AimOnTargetChange(kAimNone, 42));       // acquired
	KT1_CHECK(AimOnTargetChange(41, 42));             // switched
	KT1_CHECK(AimOnTargetChange(42, kAimGround));     // ordered onto the ground
	KT1_CHECK(!AimOnTargetChange(42, 42));
	KT1_CHECK(!AimOnTargetChange(42, kAimNone));      // lost: nothing to aim at
}

// Two guns on one arm, both asked to aim every 15 steps: the used one wants `pitch` (degrees) at 3 a step, the switched-off one
// wants 0 at 1 a step and is asked right after it. True when the used gun ever stands within its 2 degrees.
namespace {
bool SharedArmReady(float pitch, bool otherOff) {
	const auto turned = [](float at, float goal, float rate) { return at + std::fmax(-rate, std::fmin(rate, goal - at)); };
	float arm = 0, goal = 0, rate = 0;
	bool waits = false;
	for (int step = 0; step < 300; ++step) {
		arm = turned(arm, goal, rate);
		if (step % 15 == 0) { goal = pitch; rate = 3; waits = true; }
		if (waits && std::fabs(turned(arm, goal, rate) - pitch) <= 2.0f) return true;
		if (step % 15 == 0 && MayAim(otherOff, true)) { goal = 0; rate = 1; waits = false; }
	}
	return false;
}
} // namespace

KT1_CASE("PRJ-AIM-OFF-GUN", "a switched-off or other-mode weapon does not aim: it would keep the arm it shares from the gun in use") {
	KT1_CHECK(MayAim(false, true));
	KT1_CHECK(!MayAim(true, true));
	KT1_CHECK(!MayAim(false, false));
	KT1_CHECK(SharedArmReady(3.9f, false));    // the Hadean deputy at 17.5 map units: one step brings the arm near enough
	KT1_CHECK(!SharedArmReady(5.5f, false));   // at 24.5 it never did
	KT1_CHECK(SharedArmReady(5.5f, true));     // its overcharge not fitted: the arm is the gun's
}

KT1_CASE("PRJ-RACK-TIMEOUT", "a rack cut short keeps its unfired shots until its timeout; after it the salvo is full") {
	RackKeep k;
	KT1_CHECK_EQ(ResumeRack(k, 100, 6), 6);           // nothing kept: a full salvo
	KeepRack(k, 4, 100, 300);
	KT1_CHECK_EQ(ResumeRack(k, 250, 6), 4);           // inside the timeout: only the kept shots
	KT1_CHECK_EQ(ResumeRack(k, 260, 6), 6);           // used up
	KeepRack(k, 2, 100, 300);
	KT1_CHECK_EQ(ResumeRack(k, 400, 6), 6);           // timed out: reloaded
}

KT1_CASE("PRJ-MOVESPREAD-SWITCH", "06-108: the spray switches only when moving starts or stops; none without a moving spread") {
	bool was = false;
	KT1_CHECK(MoveSpreadStep(was, false, 0.1f, 0.3f) < 0.0f);
	KT1_CHECK_EQ(MoveSpreadStep(was, true, 0.1f, 0.3f), 0.3f);
	KT1_CHECK(was);
	KT1_CHECK(MoveSpreadStep(was, true, 0.1f, 0.3f) < 0.0f);   // still moving: a script value stays
	KT1_CHECK_EQ(MoveSpreadStep(was, false, 0.1f, 0.3f), 0.1f);
	bool none = false;
	KT1_CHECK(MoveSpreadStep(none, true, 0.1f, -1.0f) < 0.0f);
	KT1_CHECK(!none);
}

KT1_CASE("PRJ-REAIM-DRIFT", "DS-000108: a bearing that moves half the firing tolerance is aimed again, not after 20 degrees or 15 frames") {
	const auto apart = [](float degrees) { const float c = 2.0f * std::sin(degrees * 3.14159265f / 360.0f); return c * c; };
	const float tank = ReaimStepSq(2.0f, true);
	KT1_CHECK(!ReaimOnDrift(tank, apart(0.9f)));
	KT1_CHECK(ReaimOnDrift(tank, apart(1.1f)));                             // still inside the tolerance of 2
	KT1_CHECK(ReaimOnDrift(tank, apart(15.0f)));
	KT1_CHECK(!ReaimOnDrift(ReaimStepSq(0.0f, true), 0.0f));                // a still target is not asked for every frame
	KT1_CHECK(ReaimOnDrift(ReaimStepSq(0.01f, true), apart(0.2f)));
	KT1_CHECK(!ReaimOnDrift(ReaimStepSq(180.0f, true), apart(19.0f)));      // a loose mount keeps the stock 20 degrees
	KT1_CHECK(!ReaimOnDrift(ReaimStepSq(2.0f, false), apart(15.0f)));       // no tolerance stated: stock
}

KT1_CASE("BAL-FR-DIRECT", "audit-weapon-ballistics G1: firing_randomness is the spread of a flat weapon; an explicit spread wins") {
	KT1_CHECK_EQ(SpreadDegrees(0.0f, 2.5f), 2.5f);
	KT1_CHECK_EQ(SpreadDegrees(4.0f, 2.5f), 4.0f);
	KT1_CHECK_EQ(SpreadDegrees(0.0f, 0.0f), 0.0f);
	KT1_CHECK(SpreadIsAngular(SpreadDegrees(0.0f, 2.5f), false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(SpreadDegrees(0.0f, 2.5f), true, 0.0f, 0.0f));   // a high shell keeps its ground scatter
}

KT1_CASE("BAL-FR-FIXED", "CO13: a fixed spread radius gives an angle that shrinks with the distance; without a radius or a distance there is none") {
	KT1_CHECK(FixedSpreadDegrees(63, 756) == 1.0f && FixedSpreadDegrees(63, 378) == 2.0f);
	KT1_CHECK(FixedSpreadDegrees(504, 6048) == 1.0f);   // the same in elmos
	KT1_CHECK(FixedSpreadDegrees(0, 100) == 0.0f && FixedSpreadDegrees(63, 0) == 0.0f);
}

KT1_CASE("BAL-FR-MOVING", "audit-weapon-ballistics G2: firing_randomness_moving is the while-moving spray and switches with movement") {
	const float moving = SprayFromSpread(std::sin(SpreadDegrees(0.0f, 0.18f) * 3.14159265f / 180.0f));
	const float still = SprayFromSpread(std::sin(0.1f * 3.14159265f / 180.0f));
	bool was = false;
	KT1_CHECK_EQ(MoveSpreadStep(was, true, still, moving), moving);
	KT1_CHECK_EQ(MoveSpreadStep(was, false, still, moving), still);
	KT1_CHECK(moving > still);
}

KT1_CASE("PRJ-OFF-WHILE-TARGET", "a gun is off while the gun it names has a target, and only then") {
	bool target[2] = {false, false};
	const auto has = [&](int i) { return target[i]; };
	KT1_CHECK(!OffForOther(0, 2, 2, has));
	target[1] = true;
	KT1_CHECK(OffForOther(0, 2, 2, has));
	KT1_CHECK(!OffForOther(0, 0, 2, has));   // names none
	KT1_CHECK(!OffForOther(1, 2, 2, has));   // itself
	KT1_CHECK(!OffForOther(0, 3, 2, has));   // no such slot
}

KT1_CASE("PRJ-SHARED-CLOCK", "the two modes of one gun share its fire clock: the other waits as long, and a longer wait stays") {
	struct Gun { bool kt1SharedClock; int reloadStatus; };
	Gun normal{true, 10}, sniper{true, 500}, other{false, 0};
	ShareClock(std::vector<Gun*>{&normal, &sniper, &other}, 114);
	KT1_CHECK_EQ(normal.reloadStatus, 114);
	KT1_CHECK_EQ(sniper.reloadStatus, 500);
	KT1_CHECK_EQ(other.reloadStatus, 0);
}
