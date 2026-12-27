/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move SteerCaps: the path-corner and turn-circle caps and the travel turn step (recheck 03-100 #2, #3).

#include "../KT1Test.h"

#include <tuple>
#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/Move/SteerCaps.h"
#include "Game/KT1/Core/Move/Reverse.h"
#include "Game/KT1/Core/Move/GroupOrder.h"

using namespace KT1::Core::Move;

static bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

KT1_CASE("MOVE-TRAFFIC-ON-GROUND", "03-019/020 only live ground traffic can trigger a crossing wait or side step") {
	KT1_CHECK(GroundTraffic(false, false, false, true));
	KT1_CHECK(!GroundTraffic(false, true, false, true));
	KT1_CHECK(!GroundTraffic(false, false, true, true));
	KT1_CHECK(!GroundTraffic(false, false, false, false));
	KT1_CHECK(!GroundTraffic(true, false, false, true));
}

KT1_CASE("MOVE-HEAD-ON-SIDE", "03-117 mixed widths choose opposite world sides when meeting head-on") {
	// Played t1_land_scout_x and t2_land_msl_z. At 1.25 elmos the wide mover alone used to call them in line.
	constexpr float narrow = 8.0f;
	constexpr float wide = 12.8f;
	KT1_CHECK_EQ(HeadOnSide(1.25f, narrow, wide), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.25f, wide, narrow), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(-1.25f, wide, narrow), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(0.0f, wide, narrow), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(0.9f, narrow, wide), 1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.0f, wide, narrow), -1.0f);
	KT1_CHECK_EQ(HeadOnSide(1.25f, wide, wide), 1.0f);
}

KT1_CASE("MOVE-REVERSE-GOAL", "any goal behind is backed off to; the authored distance decides only between all the way and a swing (CAiPathSpline.cpp:1339-1352)") {
	// Played t1_land_tank_a. The M4-A acceptance goal is four map units behind it.
	const float limit = BackUpDistance(-1.0f, 35.2f, 47.2f);
	KT1_CHECK_EQ(limit, 35.2f);
	KT1_CHECK_EQ(BackUpDistance(0.0f, 35.2f, 47.2f), 0.0f);
	KT1_CHECK_EQ(BackUpDistance(-1.0f, 0.0f, 47.2f), 47.2f);
	KT1_CHECK(SelectReverse(32.0f, -1.0f, limit, true, false) == ReverseChoice::Straight);
	KT1_CHECK(SelectReverse(35.1f, -0.51f, limit, true, false) == ReverseChoice::Straight);
	KT1_CHECK(SelectReverse(35.1f, -0.50f, limit, true, false) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(limit, -1.0f, limit, true, false) == ReverseChoice::Swing);   // strictly nearer
	KT1_CHECK(SelectReverse(36.0f, -1.0f, limit, true, false) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(160.0f, -1.0f, limit, true, false) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(160.0f, 0.1f, limit, true, false) == ReverseChoice::CheckClearance);
	KT1_CHECK(SelectReverse(160.0f, 1.0f, limit, true, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(32.0f, 1.0f, limit, true, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(0.0f, -1.0f, limit, true, true) == ReverseChoice::Forward);
}

KT1_CASE("MOVE-WIDE-TURNER", "MO5: a hull with more turn radius than turn rate goes astern at any speed and slows while it turns (CAiPathSpline.cpp:1328, 1343, 1465)") {
	KT1_CHECK(TurnsWide(40, 18));      // UES0401
	KT1_CHECK(TurnsWide(40, 35));      // UAS0401
	KT1_CHECK(!TurnsWide(25, 27.5f));  // UES0302, a battleship
	KT1_CHECK(!TurnsWide(0, 90));      // no radius given
	KT1_CHECK(ReverseMayStart(false, 1, 1, true));
	KT1_CHECK(!ReverseMayStart(false, 1, 1, false));
	KT1_CHECK(WideTurnSpeed(1) == 1);
	KT1_CHECK(WideTurnSpeed(0) == 0.5f);
	KT1_CHECK(WideTurnSpeed(-0.5f) == 0.25f);
	KT1_CHECK(WideTurnSpeed(-1) == 0.25f);
}

KT1_CASE("MOVE-REVERSE-START", "03-111 a blocked turn cannot bypass the speed gate, an ongoing swing can finish") {
	constexpr float top = 27.2f / 30.0f; // played t1_land_tank_a in elmos per frame
	KT1_CHECK(!ReverseMayStart(false, top, top));
	KT1_CHECK(!ReverseMayStart(false, top * 0.5f, top));
	KT1_CHECK(ReverseMayStart(false, top * 0.49f, top));
	KT1_CHECK(ReverseMayStart(true, top, top));
	KT1_CHECK(SelectReverse(32.0f, -1.0f, 35.2f, false, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(96.0f, -1.0f, 35.2f, false, false) == ReverseChoice::Forward);
	KT1_CHECK(SelectReverse(96.0f, 0.15f, 35.2f, false, true) == ReverseChoice::Swing);
	KT1_CHECK(SelectReverse(96.0f, 0.16f, 35.2f, true, true) == ReverseChoice::CheckClearance);
	KT1_CHECK(SelectReverse(96.0f, 0.87f, 35.2f, true, true) == ReverseChoice::Forward);
}

KT1_CASE("MOVE-STEERCAP-CORNER", "a path bend caps the speed at turnRate x arrival / (sec(d/2) - 1); straight on: no cap; braking room raises it") {
	// straight on and a 5 deg bend: no cap
	KT1_CHECK_EQ(PathCornerCap(1.0f, 0.0f, 1.0f, 0.0f, 8.0f, 0.1f), 0.0f);
	KT1_CHECK_EQ(PathCornerCap(1.0f, 0.0f, 0.9961947f, 0.0871557f, 8.0f, 0.1f), 0.0f);
	// a right angle: sec(45 deg) - 1 = 0.41421, r = 8 / 0.41421 = 19.31, cap = 1.931
	KT1_CHECK(Near(PathCornerCap(1.0f, 0.0f, 0.0f, 1.0f, 8.0f, 0.1f), 1.9314f, 1e-3f));
	// a sharper bend caps lower than a gentler one
	KT1_CHECK(PathCornerCap(1.0f, 0.0f, -0.7071068f, 0.7071068f, 8.0f, 0.1f) < PathCornerCap(1.0f, 0.0f, 0.7071068f, 0.7071068f, 8.0f, 0.1f));
	// a full reversal: the cos(d/2) floor gives sec - 1 = 19, r = 8 / 19 under the 1 elmo floor: cap = turnRate
	KT1_CHECK(Near(PathCornerCap(1.0f, 0.0f, -1.0f, 0.0f, 8.0f, 0.1f), 0.1f, 1e-6f));
	// braking: at the point the cap itself; 10 elmos out at 0.05/frame^2: sqrt(1 + 1)
	KT1_CHECK_EQ(BrakeAllow(1.0f, 0.05f, 0.0f), 1.0f);
	KT1_CHECK_EQ(BrakeAllow(1.0f, 0.05f, -4.0f), 1.0f);
	KT1_CHECK(Near(BrakeAllow(1.0f, 0.05f, 10.0f), 1.4142f, 1e-3f));
}

KT1_CASE("MOVE-STEERCAP-CIRCLE", "a target off the travel direction caps the speed at share x turnRate x D / (2 sin phi); ahead or on top: none") {
	// dead ahead and on top: none
	KT1_CHECK_EQ(CircleCap(1.0f, 0.0f, 50.0f, 0.0f, 0.1f, 0.49f, 9.0f), 9.0f);
	KT1_CHECK_EQ(CircleCap(1.0f, 0.0f, 0.0f, 0.0f, 0.1f, 0.49f, 9.0f), 9.0f);
	// abeam at 20 elmos: 0.49 x 0.1 x 20 / 2 = 0.49, either side
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 0.0f, 20.0f, 0.1f, 0.49f, 9.0f), 0.49f, 1e-5f));
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 0.0f, -20.0f, 0.1f, 0.49f, 9.0f), 0.49f, 1e-5f));
	// 30 deg off at 20 elmos: sin = 0.5, cap = 0.98
	KT1_CHECK(Near(CircleCap(1.0f, 0.0f, 17.320508f, 10.0f, 0.1f, 0.49f, 9.0f), 0.98f, 1e-4f));
}

KT1_CASE("MOVE-BODY-TURN", "PARITY MO7a: on the way a hover body turns at the slower of path and facing rate, standing at the facing rate") {
	KT1_CHECK(BodyTurnRate(90, 120, true) == 90);     // XSL0103: the path is the slower
	KT1_CHECK(BodyTurnRate(310, 120, true) == 120);   // UAL0201: the body is
	KT1_CHECK(BodyTurnRate(90, 120, false) == 120);
}

KT1_CASE("MOVE-STEERCAP-TURN", "the travel heading turns at max(def rate, speed / turnRadius) a frame and wraps; no snap to the way") {
	// no radius: the def's rate; a fast small-radius unit: the radius term
	KT1_CHECK_EQ(TravelTurnLimit(100.0f, 3.0f, 0.0f, 10430.378f), 100.0f);
	KT1_CHECK(Near(TravelTurnLimit(100.0f, 3.0f, 30.0f, 10430.378f), 1043.0378f, 1e-2f));
	KT1_CHECK_EQ(TravelTurnLimit(100.0f, 0.1f, 30.0f, 10430.378f), 100.0f);
	// a half turn wanted: one frame moves only the limit
	KT1_CHECK_EQ(int(TurnHeadingToward(short(0), short(-32768), 300)), -300);
	KT1_CHECK_EQ(int(TurnHeadingToward(short(1000), short(1100), 300)), 1100);
	KT1_CHECK_EQ(int(TurnHeadingToward(short(1000), short(-1000), 300)), 700);
	// across the wrap: 32600 toward -32600 (336 units the short way) turns up through 32767
	KT1_CHECK_EQ(int(TurnHeadingToward(short(32600), short(-32600), 300)), -32636);
	// repeated steps reach the way after ceil(delta / limit) frames
	short h = 0;
	int frames = 0;
	while (h != short(16384) && frames < 100) { h = TurnHeadingToward(h, short(16384), 1000); frames++; }
	KT1_CHECK_EQ(frames, 17);
}

KT1_CASE("MOV-005-N-TURN", "SF-MOV-1 (120 degrees a second) ordered from +x to +y: at most 12 degrees in each 0.1 s, on the goal's bearing after 0.75 s") {
	constexpr float FPS = 30, UNITS_PER_DEGREE = 65536.0f / 360;
	const int limit = int(TravelTurnLimit(120 / FPS * UNITS_PER_DEGREE, 2.5f, 0, 10430.378f));   // 4 degrees a frame, no turn radius
	short h = 0;
	int frames = 0;
	while (h != short(16384) && frames < 100) {
		const short from = h;
		for (int i = 0; i < 3 && h != short(16384); ++i, ++frames) h = TurnHeadingToward(h, short(16384), limit);
		KT1_CHECK(h > from && float(h - from) <= 12 * UNITS_PER_DEGREE);
	}
	KT1_CHECK_EQ(frames, 23);                                // 90 / 4 = 22.5
}

KT1_CASE("MOV-003-J-BRAKE", "MOV-003 R2: a brake of 2.0 stops top speed 2.0 in 1.0 map unit, half of it in a quarter") {
	KT1_CHECK_EQ(BrakeAllow(0.0f, 2.0f, 1.0f), 2.0f);        // v = sqrt(2 x 2.0 x 1.0)
	KT1_CHECK_EQ(BrakeAllow(0.0f, 2.0f, 0.25f), 1.0f);
	KT1_CHECK_EQ(BrakeAllow(0.0f, 2.0f, 0.0f), 0.0f);
}

KT1_CASE("MOVE-STANDS-FAST", "MO3a: a unit its script or its task holds takes no push; one that only works does (faf-re Sim.cpp:26805, 26823-26830)") {
	KT1_CHECK(StandsFast(true, false));      // a gun that unpacks and locks its motion
	KT1_CHECK(StandsFast(false, true));      // a commander's upgrade, a teleport
	KT1_CHECK(!StandsFast(false, false));    // an engineer that builds, a tank that shoots
}

KT1_CASE("MOVE-SHIPS-PASS", "MO3a (Sim.cpp:26673): contact of two ships under way moves neither; a standing ship and any other pair keep their rule") {
	KT1_CHECK(ShipsPass(true, true, true));
	KT1_CHECK(!ShipsPass(true, true, false));    // the other one stands: an obstacle
	KT1_CHECK(!ShipsPass(true, false, true));    // a hover unit
	KT1_CHECK(!ShipsPass(false, true, true));
	KT1_CHECK(!ShipsPass(false, false, true));   // two tanks push each other
}

KT1_CASE("MOVE-IDLE-SEPARATE", "F1 crowding (FAF P5): two idle overlapping units are pushed apart; an idle unit still holds against a mover") {
	// before the fix an idle unit always held: both idle and overlapping, neither took a push (0.605 elmos apart for 10 s in KT1)
	KT1_CHECK(!HoldsInPair(true, true, true, true));
	KT1_CHECK(HoldsInPair(true, false, true, true));     // idle against a mover: holds (SupComGoRound kept)
	KT1_CHECK(!HoldsInPair(false, true, true, true));    // the mover never holds
	KT1_CHECK(HoldsInPair(true, true, false, true));     // a near miss of two idle units: no separation drift
	KT1_CHECK(HoldsInPair(true, true, true, false));     // switch off: the old rule
	// PTH-002 R8: the one at rest first is not moved by one that ends its order on top of it
	KT1_CHECK(RestedFirst(476, 511, true, true));
	KT1_CHECK(!RestedFirst(511, 476, true, true));
	KT1_CHECK(RestedFirst(476, NOT_RESTED, true, true));     // the other's order ended in this very step
	KT1_CHECK(!RestedFirst(476, 476, true, true));           // the same step: they share the push
	KT1_CHECK(!RestedFirst(476, 511, false, true));          // pr-move-90, MO14: the later one is too heavy to be pushed, so this one goes
	KT1_CHECK(!RestedFirst(476, NOT_RESTED, false, true));   // against a mover the pair's rule above decides
	KT1_CHECK(!RestedFirst(476, 511, true, false));          // switch off: they share the push
	// PTH-002-J: a standing unit is an obstacle outside the goal's crowd, and inside it to a unit that only rolls out
	KT1_CHECK(StandingStops(true, true, true, true));
	KT1_CHECK(StandingStops(true, false, true, false));
	KT1_CHECK(StandingStops(false, false, true, true));     // its order has ended, still rolling: stops at the contact
	KT1_CHECK(!StandingStops(false, true, true, true));     // still driving: on between the others (PTH-004-A, MOV-018-F)
	KT1_CHECK(!StandingStops(false, false, false, true));   // at rest: the settle push alone
	KT1_CHECK(!StandingStops(false, false, true, false));   // switch off: the old rule
	// PTH-009-B: the steps of L21586 that were refused, the tank seen from the engineer
	KT1_CHECK(KeepsOff(-12.0f, 0.7f, -0.67f, -0.59f));   // back and to the side
	KT1_CHECK(KeepsOff(-10.6f, 5.9f, -0.03f, -0.06f));   // along the engineer's side, rounded to the grid
	KT1_CHECK(!KeepsOff(-12.0f, 0.7f, 0.9f, 0.0f));      // into it
	KT1_CHECK(!KeepsOff(-10.6f, 5.9f, 0.4f, -0.8f));     // past its corner, but closer
}

KT1_CASE("MOVE-CLOSED-IN", "MO14: a unit among standing ones is closed in when no step leads away from all of them") {
	struct Place { float x, z; };
	const auto closed = [](std::vector<Place> p) { return ClosedIn(static_cast<int>(p.size()), [&](int i) { return p[i]; }); };
	KT1_CHECK(closed({{7.0f, 8.1f}, {7.0f, -7.9f}, {-9.0f, 8.1f}, {-9.0f, -7.9f}}));   // L21976: the commander at (1807, 1608.1)
	KT1_CHECK(closed({{0.0f, 8.0f}, {0.0f, -8.0f}}));                                  // right between two
	KT1_CHECK(closed({{8.0f, 0.0f}, {-4.0f, 7.0f}, {-4.0f, -7.0f}}));
	KT1_CHECK(!closed({}));
	KT1_CHECK(!closed({{8.0f, 0.0f}}));
	KT1_CHECK(!closed({{8.0f, 8.0f}, {8.0f, -8.0f}}));                                 // both behind it: straight on
	KT1_CHECK(!closed({{-10.0f, 6.0f}, {-10.0f, -6.0f}, {-12.0f, 0.0f}}));             // a crowd ahead: it can back out
	KT1_CHECK(!closed({{8.0f, 0.0f}, {6.0f, 0.0f}}));
	KT1_CHECK(StandsInTheWay(false, false));    // stands
	KT1_CHECK(StandsInTheWay(true, false));     // pushed at, but it goes nowhere (L22070)
	KT1_CHECK(StandsInTheWay(false, true));     // on its way, held for now
	KT1_CHECK(!StandsInTheWay(true, true));     // drives off by itself
}

KT1_CASE("MOVE-SETTLE-PUSH", "unit jitter (owner 2026-12-19): standing overlapping units settle as in the original, no 1-elmo floor") {
	// under the original's 0.001 threshold nothing moves (ours pushed 0.5 elmos plus a sideways slide every frame)
	KT1_CHECK_EQ(SettleStep(0.0005f, 0.5f), 0.0f);
	KT1_CHECK_EQ(SettleStep(-1.0f, 0.5f), 0.0f);
	// equal masses: each takes half, so the pair just touches after one step
	KT1_CHECK_EQ(SettleStep(2.0f, 0.5f), 1.0f);
	// the other cannot be pushed: this one takes it all; a share is never above 1
	KT1_CHECK_EQ(SettleStep(2.0f, 1.0f), 2.0f);
	KT1_CHECK_EQ(SettleStep(2.0f, 3.0f), 2.0f);
	// the mean of n steps, and never more than 0.2 of top speed
	KT1_CHECK_EQ(SettleScale(1.0f, 2, 10.0f), 0.5f);    // mean 0.5, under the cap 2
	KT1_CHECK_EQ(SettleScale(8.0f, 2, 10.0f), 0.25f);   // mean 4, cut to 2
	KT1_CHECK_EQ(SettleScale(0.0f, 3, 10.0f), 0.0f);
	KT1_CHECK_EQ(SettleScale(1.0f, 0, 10.0f), 0.0f);
	// a row of five standing units 1 elmo too close each (radius 4, centres 7 apart): settles; no frame ever opens an
	// overlap larger than the starting one (the averaged push can ripple slightly near the 0.001 threshold, as diffusion does)
	float x[5] = {0.0f, 7.0f, 14.0f, 21.0f, 28.0f};
	float prevWorst = 1.0f;
	for (int frame = 0; frame < 300; frame++) {
		float step[5] = {};
		int n[5] = {};
		for (int i = 0; i < 4; i++) {
			const float pen = 8.0f - (x[i + 1] - x[i]);
			const float s = SettleStep(pen, 0.5f);
			if (s > 0.0f) { step[i] -= s; step[i + 1] += s; n[i]++; n[i + 1]++; }
		}
		float worst = 0.0f;
		for (int i = 0; i < 5; i++) {
			const float len = std::fabs(step[i]);
			x[i] += step[i] * SettleScale(len, n[i], 10.0f);
		}
		for (int i = 0; i < 4; i++) worst = std::fmax(worst, 8.0f - (x[i + 1] - x[i]));
		KT1_CHECK(worst <= 1.0f + 1e-6f);
		prevWorst = worst;
	}
	KT1_CHECK(prevWorst < 0.01f);
}

KT1_CASE("MOV-DS29-GROUP-ORDER-NO-PUSH", "DS-000029: units whose head commands are one shared player order do not push each other, as FAF") {
	using namespace KT1::Core::Move;
	const uint64_t a = IssueId(100, 0), b = IssueId(100, NextCountInFrame(100, 100, 0)), c = IssueId(101, NextCountInFrame(101, 100, 1));
	KT1_CHECK(a != 0 && a != b && b != c && a != c);            // each order its own id, never 0
	KT1_CHECK(SharedHeadOrder(a, 10, a, 10));                    // one group Move: no push
	KT1_CHECK(!SharedHeadOrder(a, 10, b, 10));                   // two separate Move clicks: push as before
	KT1_CHECK(!SharedHeadOrder(a, 10, a, 20));                   // same issue, different command
	KT1_CHECK(!SharedHeadOrder(0, 10, 0, 10));                   // internal orders carry no issue
	// MO3b: a formation order, answered a pass later: one mark for its units, never that of a player's order of the frame
	KT1_CHECK(BatchIssueId(100, 0) != a && BatchIssueId(100, 0) != b && BatchIssueId(100, 0) != BatchIssueId(100, 1));
	KT1_CHECK(BatchIssueId(100, 0x7FFE) < BatchIssueId(101, 0) && BatchIssueId(100, 0x7FFE) >> 16 == 100);
	// PTH-009: a script's order to several units is one command too, apart from the player's and the formations' of the frame
	KT1_CHECK(SharedHeadOrder(ScriptIssueId(100, 0), 10, ScriptIssueId(100, 0), 10));
	KT1_CHECK(ScriptIssueId(100, 0) != ScriptIssueId(100, 1) && ScriptIssueId(100, 0) != ScriptIssueId(101, 0));
	KT1_CHECK(ScriptIssueId(100, 0) > IssueId(100, 0x3FFF) && ScriptIssueId(100, 0x3FFF) < BatchIssueId(100, 0));
	// MO3a: mates of one formation, whatever order each is at; none for two that are in no formation
	KT1_CHECK(FormationMates(7, 7) && !FormationMates(7, 8) && !FormationMates(7, 0) && !FormationMates(0, 0));
}

KT1_CASE("MOVE-SIDE-GRIP", "a surface unit grips sideways with its own steer force, else with its acceleration") {
	KT1_CHECK_EQ(SideGrip(10.0f, 3.0f), 10.0f);
	KT1_CHECK_EQ(SideGrip(0.0f, 3.0f), 3.0f);
	// a step of 1 along x, now travelling along z: a grip of 0.25 leaves 0.75, 0.5, 0.25, 0
	float x = 1.0f, z = 0.0f;
	for (const float want : {0.75f, 0.5f, 0.25f, 0.0f}) {
		SideCarry(x, z, 0.0f, 1.0f, 0.25f, x, z);
		KT1_CHECK_EQ(x, want);
		KT1_CHECK_EQ(z, 0.0f);
	}
	// straight on, forwards or backing: nothing sideways
	SideCarry(0.0f, -0.8f, 0.0f, 1.0f, 0.03f, x, z);
	KT1_CHECK_EQ(x, 0.0f);
	KT1_CHECK_EQ(z, 0.0f);
}

KT1_CASE("MOVE-STEP-CAP", "a unit that slides in a turn never goes faster than its top speed, and gets to a place beside it") {
	using namespace KT1::Core::Move;
	float cx = 0.3f, cz = 0.4f;
	StepCap(cx, cz, 0.5f);   // at the limit: as it was
	KT1_CHECK(cx == 0.3f && cz == 0.4f);
	StepCap(cx, cz, 0.25f);
	KT1_CHECK(std::fabs(cx - 0.15f) < 1e-6f && std::fabs(cz - 0.2f) < 1e-6f);
	// the unit of FRM-001-E, map units and seconds: top speed 2.5, turn 120 degrees, grip 2; the place is 3 to its side and 3 behind
	const auto drive = [](bool capped, float& fastest) {
		const float dt = 1.0f / 30.0f, speed = 2.5f, turn = 2.0944f;
		float x = 0.0f, z = 0.0f, h = 0.0f, vx = 0.0f, vz = speed;
		fastest = 0.0f;
		for (int f = 0; f < 600; f++) {
			const float dx = -3.0f - x, dz = -3.0f - z;
			if (dx * dx + dz * dz < 1.0f) return f;
			const float off = std::remainder(std::atan2(dx, dz) - h, 6.2831853f);
			h += std::fmax(-turn * dt, std::fmin(turn * dt, off));
			const float ux = std::sin(h), uz = std::cos(h);
			float sx, sz;
			SideCarry(vx, vz, ux, uz, 2.0f * dt, sx, sz);
			vx = ux * speed + sx;
			vz = uz * speed + sz;
			if (capped) StepCap(vx, vz, speed);
			fastest = std::fmax(fastest, std::sqrt(vx * vx + vz * vz));
			x += vx * dt;
			z += vz * dt;
		}
		return -1;
	};
	float fastest = 0.0f;
	KT1_CHECK(drive(false, fastest) < 0 && fastest > 10.0f);   // as it was: never there, ever faster
	const int there = drive(true, fastest);
	KT1_CHECK(there > 0 && there < 150);
	KT1_CHECK(fastest <= 2.5f + 1e-4f);
}

namespace {
struct Turned { float x, z, side; };
// a unit at speed (elmos a frame) along x turns to z at rate (radians a frame), then drives on: where it is after frames
Turned TurnLeft(float speed, float rate, float grip, int frames) {
	const float c = std::cos(rate), s = std::sin(rate);
	float dx = 1.0f, dz = 0.0f, vx = speed, vz = 0.0f;
	Turned t{0.0f, 0.0f, 0.0f};
	for (int f = 0; f < frames; f++) {
		const float nx = dx * c - dz * s, nz = dx * s + dz * c;
		if (nx > 0.0f) { dx = nx; dz = nz; } else { dx = 0.0f; dz = 1.0f; }
		float sx, sz;
		SideCarry(vx, vz, dx, dz, grip, sx, sz);
		vx = dx * speed + sx;
		vz = dz * speed + sz;
		t.x += vx;
		t.z += vz;
		const float side = std::sqrt(sx * sx + sz * sz);
		t.side = (side > t.side)? side: t.side;
	}
	return t;
}
} // namespace

namespace {
// a unit in the mouth of a gap its own width, off its line by off elmos, facing in: the frames until it drives in, or limit. As in the ground
// step: a step that does not fit goes sideways onto the line instead, by at most its own length
int FramesToEnter(float off, float speed, float grip, bool guarded, int limit) {
	float vx = 0.0f, vz = 0.0f;
	bool linedUp = false;
	for (int f = 0; f < limit; f++) {
		float sx = 0.0f, sz = 0.0f;
		if (!guarded || CarriesSide(linedUp)) SideCarry(vx, vz, 1.0f, 0.0f, grip, sx, sz);
		linedUp = false;
		const float x = speed + sx, z = sz;
		if (std::abs(off + z) < 0.01f) return f;
		linedUp = true;
		vx = 0.0f;
		if (std::abs(z) > std::abs(x)) {   // more sideways than on: the sideways part is taken whole
			vz = z;
		} else {
			const float m = std::min(std::abs(off), std::sqrt(x * x + z * z));
			vz = (off > 0.0f)? -m: m;
		}
		off += vz;
	}
	return limit;
}
} // namespace

KT1_CASE("MOVE-LINE-UP", "a step onto the line of a gap ends there: its sideways speed is not carried past it (PTH-002-A)") {
	KT1_CHECK(CarriesSide(false) && !CarriesSide(true));
	constexpr float speed = 32.0f / 30.0f, grip = 0.03f;   // the case's tank: 2 cells of 16 a second
	for (const float off : {6.0f, -6.0f, 3.2f, 0.4f})
		KT1_CHECK(FramesToEnter(off, speed, grip, true, 600) <= int(std::abs(off) / speed) + 2);
	KT1_CHECK_EQ(FramesToEnter(6.0f, speed, grip, false, 600), 600);   // carried on: past the line and back for good (L22214)
}

KT1_CASE("MOVE-SIDE-GRIP-TURN", "a land unit's quarter turn: wider with a weak grip, unchanged with a strong one, the same on every run") {
	constexpr float speed = 0.8f, rate = 1.5707964f / 30.0f;   // 3 map units a second, 90 degrees a second
	constexpr float turnForce = speed * rate;                  // what the turn asks for each frame
	const Turned weak = TurnLeft(speed, rate, 0.5f * turnForce, 120);
	const Turned strong = TurnLeft(speed, rate, 1.01f * turnForce, 120);
	const Turned none = TurnLeft(speed, rate, speed, 120);     // grips everything: the body's own arc
	KT1_CHECK(strong.side == 0.0f);
	KT1_CHECK(strong.x == none.x && strong.z == none.z);
	KT1_CHECK(weak.side > 0.0f && weak.side < speed);
	KT1_CHECK(weak.x > none.x + 1.0f);
	const Turned again = TurnLeft(speed, rate, 0.5f * turnForce, 120);
	KT1_CHECK(again.x == weak.x && again.z == weak.z);
}

KT1_CASE("MOVE-PASS-BESIDE", "a step past a parked unit is taken when the footprints as they stand are apart after it, whatever map squares they share") {
	// PTH-004-B, seed 6: footprints of 16 (reach 16); the tank at (1725.5, 1207.1), a parked one at (1737.9, 1188.2)
	KT1_CHECK(StaysClear(-12.4f, 18.9f, 0.45f, 0.3f, 16.0f));      // past its side, 2.9 apart: refused before
	KT1_CHECK(!KeepsOff(-12.4f, 18.9f, 0.45f, -0.3f));             // comes closer, so the rule above does not take it
	KT1_CHECK(!StaysClear(-12.4f, 16.2f, 0.45f, -0.3f, 16.0f));    // turned into it
	KT1_CHECK(StaysClear(-16.9f, 0.0f, 0.5f, 0.0f, 16.0f));        // up to it
	KT1_CHECK(!StaysClear(-16.2f, 0.0f, 0.5f, 0.0f, 16.0f));       // and no further
	// seed 3: steered at a point behind the parked one, along the line of the two centres: on along its side
	const auto along = [](float dx, float dz, float sx, float sz) { const bool side = AlongSide(dx, dz, sx, sz, 16.0f); return std::make_tuple(side, sx, sz); };
	KT1_CHECK(along(-5.9f, -16.2f, 0.2f, 0.6f) == std::make_tuple(true, 0.2f, 0.0f));
	KT1_CHECK(along(-5.9f, -18.6f, 0.2f, 0.6f) == std::make_tuple(true, 0.2f, 0.6f));   // not there yet
	KT1_CHECK(along(16.1f, 3.0f, -0.6f, 0.2f) == std::make_tuple(true, 0.0f, 0.2f));
	KT1_CHECK(!std::get<0>(along(-5.9f, -12.0f, 0.2f, 0.6f)));     // on top of each other: no side
	// SupComPassTowards: that slide leads to the point behind it; PROBE-MOVE2-WORKER-ONLY-WAY: a tank on its line, the point and the goal straight on
	KT1_CHECK(SlidesOn(0.2f, 22.4f, -5.9f, 16.0f));     // on past it
	KT1_CHECK(SlidesOn(-0.2f, -10.6f, -5.9f, 16.0f));
	KT1_CHECK(!SlidesOn(0.2f, 5.9f, -5.9f, 16.0f));     // to right behind it
	KT1_CHECK(!SlidesOn(0.13f, -20.6f, 0.0f, 16.0f));   // away from it
	KT1_CHECK(!SlidesOn(0.13f, 0.0f, 0.0f, 8.0f));
	KT1_CHECK(!SlidesOn(-0.13f, -4.0f, 4.0f, 8.0f));    // off its line, and back on it
}

KT1_CASE("MOVE-BRAKE-BEHIND", "MO3: one that comes up behind a slower one driving its way brakes in time and does not run into it (L23360)") {
	using namespace KT1::Core::Move;
	const float top = 0.9f, dec = 0.05f, halves = 8.0f, margin = 2.0f;   // the T1 tank, elmos a frame
	KT1_CHECK(BehindCap(-1.0f, 0.0f, halves, margin, 0.1f, top, dec) < 0.0f);    // behind it
	KT1_CHECK(BehindCap(12.0f, 8.0f, halves, margin, 0.1f, top, dec) < 0.0f);    // beside its line
	KT1_CHECK(BehindCap(12.0f, 0.0f, halves, margin, top, top, dec) < 0.0f);     // as fast as it can go
	KT1_CHECK(BehindCap(100.0f, 0.0f, halves, margin, 0.1f, top, dec) < 0.0f);   // far ahead
	KT1_CHECK(std::fabs(BehindCap(10.0f, 0.0f, halves, margin, 0.1f, top, dec) - 0.1f) < 1e-5f);
	// the one ahead brakes to a tenth, 24 elmos before the follower
	float ahead = 24.0f, back = 0.0f, va = top, vb = top, least = 100.0f;
	for (int f = 0; f < 200; f++) {
		va = std::max(va - dec, top * 0.1f);
		const float cap = BehindCap(ahead - back, 0.0f, halves, margin, va, top, dec);
		vb = std::max(vb - dec, std::min(vb + dec, cap < 0.0f? top: cap));
		ahead += va;
		back += vb;
		least = std::min(least, ahead - back);
	}
	KT1_CHECK(least > halves);
	KT1_CHECK(std::fabs(vb - va) < 0.01f);
}

KT1_CASE("MOVE-SLIDE-OUT", "PTH-004-A (seed 6): one that clipped a parked one's corner drives on along its side") {
	const float dx = 1858.35f - 1873.0f, dz = 1152.52f - 1139.0f;   // where it stood until its order ended
	KT1_CHECK(!KeepsOff(dx, dz, -0.21f, -0.26f));                   // nearer to the centre, so refused
	KT1_CHECK(NoDeeper(dx, dz, -0.21f, -0.26f, 16.0f));
	KT1_CHECK(NoDeeper(dx, dz, -0.16f, -1.05f, 16.0f));             // the whole step, along the side and a little out
	KT1_CHECK(!NoDeeper(dx, dz, 0.2f, -1.0f, 16.0f));               // along it and in
	KT1_CHECK(!NoDeeper(dx, dz, 1.0f, 0.0f, 16.0f));                // in
	KT1_CHECK(!NoDeeper(-16.5f, 3.0f, 0.6f, 0.0f, 16.0f));          // apart: not for this rule
	// it comes free: by the steps it wants the overlap ends
	float x = dx, z = dz;
	int f = 0;
	for (; f < 60 && std::fabs(x) < 16.0f && std::fabs(z) < 16.0f; f++) {
		if (!NoDeeper(x, z, -0.16f, -1.05f, 16.0f))
			break;
		x -= 0.16f;
		z -= 1.05f;
	}
	KT1_CHECK(std::fabs(x) >= 16.0f && f < 12);
}

KT1_CASE("MOVE-WAY-OUT", "PTH-004-A (seed 6): a step leads out when it takes an overlap back and makes none deeper") {
	const float dx = 1858.393f - 1873.0f, dz = 1152.761f - 1139.0f;   // the tank in the corner of the parked one
	const auto leads = [](std::initializer_list<std::pair<float, float>> at, float sx, float sz) {
		WayOut way;
		for (const auto& [x, z]: at)
			way.Look(x, z, sx, sz, 16.0f);
		return way.Leads();
	};
	KT1_CHECK(leads({{dx, dz}}, -0.214f, -0.260f));                       // the step refused at f 1111
	KT1_CHECK(!leads({{dx, dz}}, 0.0f, -0.260f));                         // along the side: no overlap taken back
	KT1_CHECK(!leads({{dx, dz}}, 0.3f, -0.260f));                         // further in
	KT1_CHECK(!leads({{-16.2f, 0.0f}}, -0.3f, 0.0f));                     // within the contact's margin, but apart
	KT1_CHECK(!leads({{dx, dz}, {16.1f, 0.0f}}, -0.214f, -0.260f));       // into another one
	KT1_CHECK(leads({{dx, dz}, {17.0f, 0.0f}}, -0.214f, -0.260f));        // that one stays clear
}
