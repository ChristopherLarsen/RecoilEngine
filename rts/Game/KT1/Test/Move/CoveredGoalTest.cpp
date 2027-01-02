/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 regression cases for PTH-008 covered goals (SupComGroundMoveType::ClassifyCoveredGoal, CoveredStopOnContact).

#include "../KT1Test.h"

#include <thread>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/CoveredGoal.h"
#include "Game/KT1/Core/Move/StepAsks.h"

using namespace KT1::Core::Move;

namespace {
// the engine's values: COVER_NEAR 2 squares, COVER_LANE_REACH 8, COVER_LANE_SHIFT 1, COVER_CLEARANCE 1 (SQUARE_SIZE 8)
const CoverParams P = {16.0f, 64.0f, 8.0f, 8.0f};
constexpr float CONTACT_REACH = 64.0f;
}

KT1_CASE("COVER-L20192", "a goal crowd standing after the order is rechecked without contact and ends the 13-elmo stop") {
	// L20192 same-goal course: tank 4 (unit 7858) ordered to (1204.69, 978.04) while three tanks stood round it; it held at
	// (1203.844, 964.848), 13.2 elmos short, with its move active from f1637 to f2440
	const float gx = 1204.69f, gz = 978.04f;
	const float mx = 1203.844f, mz = 964.848f;
	const std::vector<CoverBox> crowd = {
		{1200.167f, 983.451f, 8.0f, 8.0f},
		{1208.884f, 975.742f, 8.0f, 8.0f},
		{1198.663f, 974.816f, 8.0f, 8.0f},
	};

	// the goal is covered with every lane shut: R4b, stop at first contact
	const CoverResult r = ClassifyCover(gx, gz, crowd, P);
	KT1_CHECK(r.cover.size() == 3u);
	KT1_CHECK(r.open == 0);
	KT1_CHECK(r.cls == COVER_STOP);

	// the stop point is within the contact reach
	const float d = std::sqrt((mx - gx) * (mx - gx) + (mz - gz) * (mz - gz));
	KT1_CHECK(d > 13.0f && d < 13.5f);
	KT1_CHECK(d <= CONTACT_REACH);

	// the bug: read NONE at the order, the goal crowd is no obstacle, so no contact ever registers. The recheck must still run
	const CoverStep first = CoverContactStep(COVER_NONE, true, false, true);
	KT1_CHECK(first.recheck);
	KT1_CHECK(!first.stop);
	// after the recheck the goal is STOP, its crowd counts as contact, and the move ends
	KT1_CHECK(CoverContactStep(r.cls, true, true, false).stop);
	// not before the 15-frame recheck is due, and never out of reach
	KT1_CHECK(!CoverContactStep(COVER_NONE, true, false, false).recheck);
	KT1_CHECK(!CoverContactStep(COVER_NONE, false, true, true).recheck);
	KT1_CHECK(!CoverContactStep(COVER_STOP, false, true, false).stop);
	// no timeout: STOP without contact does not end the move
	KT1_CHECK(!CoverContactStep(COVER_STOP, true, false, false).stop);
}

KT1_CASE("COVER-OPEN-LANE", "four tanks at the corners round the goal, touching the mover's place there: crossed (R4), no stop at the crowd") {
	// PTH-008-D's crowd: centres a tank width either side of the goal
	const std::vector<CoverBox> corners = {{1184.0f, 984.0f, 8.0f, 8.0f}, {1216.0f, 984.0f, 8.0f, 8.0f}, {1184.0f, 1016.0f, 8.0f, 8.0f}, {1216.0f, 1016.0f, 8.0f, 8.0f}};
	const CoverResult r = ClassifyCover(1200.0f, 1000.0f, corners, P);
	KT1_CHECK(r.cls == COVER_CROSS);
	KT1_CHECK(!CoverContactStep(r.cls, true, true, false).stop);
	// one-sided crowd: not covered
	const std::vector<CoverBox> side = {{1190.0f, 1010.0f, 8.0f, 8.0f}, {1210.0f, 1010.0f, 8.0f, 8.0f}};
	KT1_CHECK(ClassifyCover(1200.0f, 1000.0f, side, P).cls == COVER_NONE);
}

KT1_CASE("COVER-CLEAR-GOAL", "L-0001: a clear goal between three standing tanks is reached by the gap that is wide enough") {
	const float gx = 1200.0f, gz = 1000.0f;
	const std::vector<CoverBox> three = {{gx - 22.0f, gz, 8.0f, 8.0f}, {gx + 4.0f, gz + 22.0f, 8.0f, 8.0f}, {gx + 4.0f, gz - 22.0f, 8.0f, 8.0f}};
	const CoverResult r = ClassifyCover(gx, gz, three, P);
	KT1_CHECK(r.cls == COVER_ARRIVE);
	KT1_CHECK(!CoverContactStep(r.cls, true, true, false).stop);
	KT1_CHECK(CrossHoldReleases(r.cls));

	// from the west, behind the first tank: round the outside to the east, where the gap is 28 elmos, and in to the goal
	for (const int side: {1, -1}) {
		const std::vector<CoverPoint> way = CoverRoute(gx, gz, gx - 60.0f, gz, r.lane, 8.0f, side);
		KT1_CHECK(way.size() >= 3u);
		KT1_CHECK(way.back().x == gx && way.back().z == gz);
		// no step of it, the mover's footprint included, meets a standing tank
		float px = gx - 60.0f, pz = gz;
		bool clear = true;
		for (const CoverPoint& p: way) {
			for (int n = 0; n <= 32; n++) {
				const float t = n / 32.0f;
				clear &= GoalPlaceClear(px + (p.x - px) * t, pz + (p.z - pz) * t, r.lane, 7.0f);
			}
			px = p.x;
			pz = p.z;
		}
		KT1_CHECK(clear);
	}
	// the same at twice the size: a wide mover's corners stay clear of the crowd too, all the way round
	const std::vector<CoverBox> large = {{gx - 44.0f, gz, 16.0f, 16.0f}, {gx + 8.0f, gz + 44.0f, 16.0f, 16.0f}, {gx + 8.0f, gz - 44.0f, 16.0f, 16.0f}};
	for (const int side: {1, -1}) {
		const std::vector<CoverPoint> way = CoverRoute(gx, gz, gx - 120.0f, gz, large, 16.0f, side);
		KT1_CHECK(way.size() >= 3u);
		float px = gx - 120.0f, pz = gz;
		bool clear = true;
		for (const CoverPoint& p: way) {
			for (int n = 0; n <= 64; n++) {
				const float t = n / 64.0f;
				clear &= GoalPlaceClear(px + (p.x - px) * t, pz + (p.z - pz) * t, large, 15.0f);
			}
			px = p.x;
			pz = p.z;
		}
		KT1_CHECK(clear);
	}
	// from the east the line is open: straight in
	KT1_CHECK(CoverRoute(gx, gz, gx + 60.0f, gz, r.lane, 8.0f, 1).size() == 1u);
	// a mover too wide for every gap does not fit at the goal or between them: as before, not an arrival
	KT1_CHECK(ClassifyCover(gx, gz, three, {16.0f, 64.0f, 8.0f, 8.0f, 16.0f}).cls != COVER_ARRIVE);

	// R4b: a ring of eight touching tanks, and R4c: its far tank gone, a gap one tank wide: neither is entered
	std::vector<CoverBox> ring;
	for (int x = -1; x <= 1; x++) {
		for (int z = -1; z <= 1; z++) {
			if (x != 0 || z != 0)
				ring.push_back({gx + x * 16.0f, gz + z * 16.0f, 8.0f, 8.0f});
		}
	}
	KT1_CHECK(ClassifyCover(gx, gz, ring, P).cls == COVER_STOP);
	for (size_t i = 0; i < ring.size(); i++) {
		if (ring[i].x == gx + 16.0f && ring[i].z == gz) {
			ring.erase(ring.begin() + i);
			break;
		}
	}
	KT1_CHECK(ring.size() == 7u);
	KT1_CHECK(ClassifyCover(gx, gz, ring, P).cls == COVER_STOP);
	KT1_CHECK(!CoverWayOpen(gx, gz, 1.0f, 0.0f, ring, 8.0f));
	KT1_CHECK(CoverRoute(gx, gz, gx - 60.0f, gz, ring, 8.0f, 1).empty());
}

KT1_CASE("COVER-PASSING-BLOCK", "a blocker that moves away is not a covered goal: the move goes on to the goal") {
	// L20192's crowd while one of the three is still moving (moving units are not standing, so not in the set): two standing
	// tanks on one side of the goal do not cover it, so the recheck leaves it NONE and nothing stops the move early, even in
	// contact with a passing unit
	const float gx = 1204.69f, gz = 978.04f;
	const std::vector<CoverBox> twoStanding = {{1200.167f, 983.451f, 8.0f, 8.0f}, {1208.884f, 975.742f, 8.0f, 8.0f}};
	const CoverResult r = ClassifyCover(gx, gz, twoStanding, P);
	KT1_CHECK(r.cls == COVER_NONE);
	KT1_CHECK(!CoverContactStep(r.cls, true, true, true).stop);
	// the blocker gone entirely: still NONE, still no stop
	KT1_CHECK(ClassifyCover(gx, gz, {}, P).cls == COVER_NONE);
	// the same goal once all three stand (stays covered): STOP, and the move ends at contact (R4b)
	const std::vector<CoverBox> threeStanding = {{1200.167f, 983.451f, 8.0f, 8.0f}, {1208.884f, 975.742f, 8.0f, 8.0f}, {1198.663f, 974.816f, 8.0f, 8.0f}};
	const CoverResult s = ClassifyCover(gx, gz, threeStanding, P);
	KT1_CHECK(s.cls == COVER_STOP);
	KT1_CHECK(CoverContactStep(s.cls, true, true, false).stop);
	// the classification reads only the units' boxes: it never moves the accepted goal (the stop sets the arrival flag only)
	KT1_CHECK(threeStanding[0].x == 1200.167f && threeStanding[2].z == 974.816f);
}

KT1_CASE("COVER-QUEUED-AFTER-STOP", "a Move queued after the R4b stop is classified anew and runs normally") {
	// after the stop the next order's goal is classified at its start (ClassifyCoveredGoal resets coveredGoal): an open goal
	// 300 elmos away reads NONE and the crowd left behind neither stops nor holds it
	const std::vector<CoverBox> crowd = {{1200.167f, 983.451f, 8.0f, 8.0f}, {1208.884f, 975.742f, 8.0f, 8.0f}, {1198.663f, 974.816f, 8.0f, 8.0f}};
	const CoverResult next = ClassifyCover(1504.0f, 978.0f, crowd, P);
	KT1_CHECK(next.cls == COVER_NONE);
	KT1_CHECK(next.lane.empty());
	// leaving the crowd in contact, the next move is out of its goal's reach and NONE: no recheck, no stop
	const CoverStep leaving = CoverContactStep(next.cls, false, true, true);
	KT1_CHECK(!leaving.recheck && !leaving.stop);
	// at its own goal, in contact with nothing standing there: a recheck finds NONE and the ordinary arrival ends it
	KT1_CHECK(!CoverContactStep(next.cls, true, false, true).stop);
}

KT1_CASE("COVER-COVERED-AT-START", "KT1-T4-1321: a goal already covered when the Move starts stops at contact and the order finishes") {
	// tanks 1-3 stood in their final places before tank 4's Move (f1026): the order-time classification is STOP
	const float gx = 1204.69f, gz = 978.04f;
	const std::vector<CoverBox> crowd = {{1200.167f, 983.451f, 8.0f, 8.0f}, {1208.884f, 975.742f, 8.0f, 8.0f}, {1198.663f, 974.816f, 8.0f, 8.0f}};
	const int atStart = ClassifyCover(gx, gz, crowd, P).cls;
	KT1_CHECK(atStart == COVER_STOP);
	// the recheck runs on a STOP goal too and finds it still covered; the move ends at first contact
	KT1_CHECK(CoverContactStep(atStart, true, true, true).recheck);
	KT1_CHECK(ClassifyCover(gx, gz, crowd, P).cls == COVER_STOP);
	KT1_CHECK(CoverContactStep(atStart, true, true, false).stop);

	// the command AI after the stop (MobileCAI::ExecuteMove). L20208/handoff: ONE R4b stop, then Done, no path,
	// at-goal false, same tag. ExecuteMove's IsMovingTowards(checkProgress=false) stays true for the same goal and
	// radius, so nothing is re-sent; the order finishes only through IsAtGoal. Before bcf767126e atGoal stayed false
	// 13-14 elmos out (radius 8): no re-send, no finish, the unit sat still (41.53 s / 30.73 s).
	struct Cai { int resends = 0; bool finished = false; };
	const auto execute = [](Cai& cai, bool holds, bool atGoalMarked) {
		const bool movingTowards = true;   // checkProgress=false ignores progressState Done
		if (!movingTowards) cai.resends++;
		if (CoverStoppedMoveFinishes(holds, atGoalMarked)) cai.finished = true;  // IsAtGoal -> FinishCommand
	};
	Cai before, after, afterNoHold;
	for (int frame = 0; frame < 30; frame++) {
		execute(before, false, false);
		execute(after, CoverStopHoldsOrder(true, true, true, 7, 7), true);
		execute(afterNoHold, false, true);  // completion does not depend on the hold
	}
	KT1_CHECK(before.resends == 0 && !before.finished);
	KT1_CHECK(after.resends == 0 && after.finished);
	KT1_CHECK(afterNoHold.resends == 0 && afterNoHold.finished);

	// a Move queued after the stop, to another point, is not held: it is sent and runs normally
	KT1_CHECK(!CoverStopHoldsOrder(true, false, true, 7, 7));
	// no stop, no hold (a passing block or an open goal keeps the ordinary arrival); away from the goal, no hold
	KT1_CHECK(!CoverStopHoldsOrder(false, true, true, 7, 7));
	KT1_CHECK(!CoverStopHoldsOrder(true, true, false, 7, 7));
}

KT1_CASE("COVER-NEAR-QUEUED-MOVES", "two queued Moves under 8 elmos apart: the second does not inherit the first's R4b stop") {
	// Move A (tag 11) stopped at its covered goal; Move B (tag 12) queued 5 elmos away. ExecuteMove finishes A without
	// StopMove (more moves queued), so coverStopped is still set when B asks IsMovingTowards/IsAtGoal with B at the front
	const float ax = 1204.69f, az = 978.04f, bx = 1208.69f, bz = 981.04f;
	const bool sameSquare = ((bx - ax) * (bx - ax) + (bz - az) * (bz - az)) <= 8.0f * 8.0f;
	KT1_CHECK(sameSquare);
	KT1_CHECK(CoverStopHoldsOrder(true, sameSquare, true, 11, 11));    // A itself: held, finishes
	KT1_CHECK(!CoverStopHoldsOrder(true, sameSquare, true, 11, 12));   // B: not held, sent and run as its own order
	KT1_CHECK(!CoverStopHoldsOrder(true, sameSquare, true, 11, -1));   // empty queue: nothing to hold
	KT1_CHECK(!CoverStopHoldsOrder(true, sameSquare, true, -1, -1));   // no stopped tag recorded
}

KT1_CASE("COVER-CROSS-HOLD-RELEASE", "DS-000002: a CROSS hold beyond the crowd ends when the crowd leaves; it stays while the crowd stands") {
	const float gx = 1200.0f, gz = 1000.0f;
	const CoverBox a = {1184.0f, 984.0f, 8.0f, 8.0f}, b = {1216.0f, 984.0f, 8.0f, 8.0f}, c = {1184.0f, 1016.0f, 8.0f, 8.0f}, d = {1216.0f, 1016.0f, 8.0f, 8.0f};
	const int held = ClassifyCover(gx, gz, {a, b, c, d}, P).cls;
	KT1_CHECK(held == COVER_CROSS);
	KT1_CHECK(!CrossHoldReleases(held));                                       // crowd still there: held
	KT1_CHECK(CrossHoldReleases(ClassifyCover(gx, gz, {}, P).cls));            // all blockers gone: released
	KT1_CHECK(CrossHoldReleases(ClassifyCover(gx, gz, {a}, P).cls));           // one left: not covered, released
	KT1_CHECK(CrossHoldRecheck(true, true) && !CrossHoldRecheck(true, false) && !CrossHoldRecheck(false, true));
}

KT1_CASE("COVER-REVERSED-ORDER", "the class of a crowded goal does not depend on the order the crowd arrived or is listed in") {
	const float gx = 1204.69f, gz = 978.04f;
	const CoverBox a = {1200.167f, 983.451f, 8.0f, 8.0f}, b = {1208.884f, 975.742f, 8.0f, 8.0f}, c = {1198.663f, 974.816f, 8.0f, 8.0f};
	const std::vector<std::vector<CoverBox>> orders = {{a, b, c}, {c, b, a}, {b, a, c}, {a, c, b}, {b, c, a}, {c, a, b}};
	for (const auto& o: orders) {
		const CoverResult r = ClassifyCover(gx, gz, o, P);
		KT1_CHECK(r.cls == COVER_STOP);
		KT1_CHECK(r.open == 0);
	}
	// reversed arrival: whichever tank arrives while two stand is not stopped by two (one side); the third arrival is
	KT1_CHECK(ClassifyCover(gx, gz, {c, b}, P).cls == COVER_NONE);
	KT1_CHECK(ClassifyCover(gx, gz, {c, b, a}, P).cls == COVER_STOP);
}

KT1_CASE("COVER-BLOCKER-REMOVED", "a blocker removed before contact lets the move reach the goal; removed after the stop, the order is already done") {
	const float gx = 1204.69f, gz = 978.04f;
	const CoverBox a = {1200.167f, 983.451f, 8.0f, 8.0f}, b = {1208.884f, 975.742f, 8.0f, 8.0f}, c = {1198.663f, 974.816f, 8.0f, 8.0f};
	// early: STOP at the order, one tank leaves before contact. The recheck (15 frames, within reach) runs on a STOP goal
	// too and finds two on one side: NONE, the crowd is no obstacle and the move goes on to the ordinary arrival
	KT1_CHECK(ClassifyCover(gx, gz, {a, b, c}, P).cls == COVER_STOP);
	KT1_CHECK(ClassifyCover(gx, gz, {a, b}, P).cls == COVER_NONE);
	KT1_CHECK(CoverContactStep(COVER_STOP, true, false, true).recheck);
	KT1_CHECK(!CoverContactStep(COVER_STOP, true, false, true).stop);   // no contact yet: no stop, no timeout
	KT1_CHECK(!CoverContactStep(COVER_NONE, true, true, false).stop);   // after the recheck: contact does not stop it
	// late: the stop already retired the order (tag 21); a blocker leaving afterwards changes nothing for it, and a new
	// Move (tag 22) to the same point is a new order: not held, sent, classified anew (NONE) and driven to the goal
	KT1_CHECK(CoverStopHoldsOrder(true, true, true, 21, 21));
	KT1_CHECK(!CoverStopHoldsOrder(true, true, true, 21, 22));
	KT1_CHECK(!CoverStopHoldsOrder(false, true, true, 21, 22));         // StopMoving cleared the stop on retirement
}

KT1_CASE("COVER-PRESSES", "PTH-009-E: to a goal that eight tanks stand on a tank presses on; at a closed ring round a clear goal it stops at contact") {
	const float gx = 3072.0f, gz = 2048.0f;
	// PTH-009-E: four by two, a tank width apart, their boxes 10.4 by 8
	std::vector<CoverBox> block;
	for (int x = 0; x < 4; x++) {
		for (int z = 0; z < 2; z++)
			block.push_back({gx + (x - 1.5f) * 16.0f, gz + (z - 0.5f) * 16.0f, 5.2f, 4.0f});
	}
	CoverParams tank = P;
	tank.moverHalf = 5.2f;
	const CoverResult r = ClassifyCover(gx, gz, block, tank);
	KT1_CHECK(r.cls == COVER_STOP);
	KT1_CHECK(!r.placeClear);
	KT1_CHECK(!CoverContactStep(r.cls, true, true, false, false).stop);  // still moving: no stop
	KT1_CHECK(CoverContactStep(r.cls, true, true, false, true).stop);    // stood still long enough: the order ends there

	// PTH-008-D2: the ring's goal is clear, so contact ends that move
	std::vector<CoverBox> ring;
	for (int x = -1; x <= 1; x++) {
		for (int z = -1; z <= 1; z++) {
			if (x != 0 || z != 0)
				ring.push_back({gx + x * 16.0f, gz + z * 16.0f, 5.2f, 4.0f});
		}
	}
	const CoverResult d2 = ClassifyCover(gx, gz, ring, tank);
	KT1_CHECK(d2.cls == COVER_STOP);
	KT1_CHECK(d2.placeClear);
}

KT1_CASE("COVER-SHARED-RALLY", "one shared rally point: each factory unit's rally Move ends at its R4b stop, even if the order hold does not apply") {
	// L20208: P5 factory, every unit rallied to (1195.75, 1009.94); three tanks stand there, the fourth (rally Move tag 4)
	// classifies STOP (open lanes 0x00) and stops 14.7 elmos out. The order stayed in the queue for ~950 frames
	const float gx = 1195.75f, gz = 1009.94f;
	// the L20192 crowd's offsets from its goal, moved to this rally point (three standing round it, no lane open)
	const CoverBox a = {gx - 4.523f, gz + 5.411f, 8.0f, 8.0f}, b = {gx + 4.194f, gz - 2.298f, 8.0f, 8.0f}, c = {gx - 6.027f, gz - 3.224f, 8.0f, 8.0f};
	const CoverResult r = ClassifyCover(gx, gz, {a, b, c}, P);
	KT1_CHECK(r.cls == COVER_STOP);
	KT1_CHECK(CoverContactStep(COVER_STOP, true, true, false).stop);
	// before: the stop set no atGoal; with the hold not applying the Move was neither re-sent nor finished
	KT1_CHECK(!CoverStoppedMoveFinishes(false, false));
	// after: the stop marks atGoal, so the rally Move finishes with or without the hold
	KT1_CHECK(CoverStoppedMoveFinishes(CoverStopHoldsOrder(true, true, true, 4, 4), true));
	KT1_CHECK(CoverStoppedMoveFinishes(CoverStopHoldsOrder(false, true, true, 4, 4), true));
	KT1_CHECK(CoverStoppedMoveFinishes(CoverStopHoldsOrder(true, true, true, 4, 5), true));
	// the next unit off the line (its own rally Move, tag 5 on its own queue) meets four standing: STOP too, and ends the same way
	const CoverBox d = {gx - 3.3f, gz - 14.3f, 8.0f, 8.0f};   // the stopped tank, 14.7 elmos out
	KT1_CHECK(ClassifyCover(gx, gz, {a, b, c, d}, P).cls == COVER_STOP);
	KT1_CHECK(CoverStoppedMoveFinishes(CoverStopHoldsOrder(true, true, true, 5, 5), true));
}

KT1_CASE("MOVE-GOAL-TAKEN", "MO3b: a goal one unit stands on is taken, though ClassifyCover calls one unit no crowd; beside it, it is not") {
	const float gx = 1000.0f, gz = 1000.0f;
	const std::vector<CoverBox> on = {{gx + 5.0f, gz - 7.0f, 8.0f, 8.0f}};
	KT1_CHECK(ClassifyCover(gx, gz, on, P).cls == COVER_NONE);
	KT1_CHECK(GoalTaken(gx, gz, on));
	KT1_CHECK(!GoalTaken(gx, gz, {{gx + 8.0f, gz, 8.0f, 8.0f}}));          // its edge on the goal
	KT1_CHECK(!GoalTaken(gx, gz, {{gx + 5.0f, gz - 12.0f, 8.0f, 8.0f}}));   // over it on one axis only
	KT1_CHECK(!GoalTaken(gx, gz, {}));
}

KT1_CASE("MOVE-CROWD-RADIUS", "MO3b: the crowd on a goal reaches toward the mover as far as its units stand too close for it to pass between") {
	const float gx = 1000.0f, gz = 1000.0f;
	std::vector<CoverBox> crowd;
	for (int i = -10; i <= 10; i++) for (int j = -10; j <= 10; j++)
		crowd.push_back({gx + 17.0f * i, gz + 17.0f * j, 8.0f, 8.0f});
	const float corner = std::sqrt(2.0f) * 178.0f, mx = gx + 400.0f, mz = gz + 300.0f;
	KT1_CHECK(std::fabs(CrowdRadius(gx, gz, mx, mz, crowd, 16.0f) - corner) < 0.1f);
	// others parked further off are not joined to it, and are if the way between them is too narrow
	crowd.push_back({gx + corner + 30.0f, gz, 8.0f, 8.0f});
	KT1_CHECK(std::fabs(CrowdRadius(gx, gz, mx, mz, crowd, 16.0f) - corner) < 0.1f);
	KT1_CHECK(CrowdRadius(gx, gz, mx, mz, crowd, 24.0f) > corner + 30.0f);
	// nobody near the goal: no crowd there
	KT1_CHECK(CrowdRadius(gx, gz, mx, mz, {{gx + 100.0f, gz, 8.0f, 8.0f}}, 16.0f) == 0.0f);
	KT1_CHECK(CrowdRadius(gx, gz, mx, mz, {}, 16.0f) == 0.0f);

	// an arm to the east is in the way of a mover there, not of one in the west; two parked in the west are not joined by it
	std::vector<CoverBox> arm;
	for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++)
		arm.push_back({gx + 17.0f * i, gz + 17.0f * j, 8.0f, 8.0f});
	for (int i = 2; i <= 9; i++)
		arm.push_back({gx + 17.0f * i, gz, 8.0f, 8.0f});
	arm.push_back({gx - 150.0f, gz, 8.0f, 8.0f});
	arm.push_back({gx - 150.0f, gz + 17.0f, 8.0f, 8.0f});
	KT1_CHECK(CrowdRadius(gx, gz, gx + 170.0f, gz, arm, 16.0f) > 160.0f);
	KT1_CHECK(CrowdRadius(gx, gz, gx - 150.0f, gz - 17.0f, arm, 16.0f) < 40.0f);
	// the core's own units on the mover's side count, and one on the goal whatever the side
	KT1_CHECK(CrowdRadius(gx, gz, gx - 150.0f, gz - 17.0f, arm, 16.0f) > 25.0f);
	KT1_CHECK(CrowdRadius(gx, gz, gx - 150.0f, gz, {{gx + 5.0f, gz, 8.0f, 8.0f}}, 16.0f) > 12.0f);
}

KT1_CASE("COVER-CROSS-LANE", "PTH-008 R4: in by the lane's near end the crossing goes through the goal from any side; straight at the stop it cuts past") {
	// PTH-008-D and -DA: four tanks, centres 16 elmos off the goal both ways; the lane along x, a mover with a half footprint of 8, clearance 4
	const std::vector<CoverBox> crowd = {{-16.0f, -16.0f, 8.0f, 8.0f}, {16.0f, -16.0f, 8.0f, 8.0f}, {-16.0f, 16.0f, 8.0f, 8.0f}, {16.0f, 16.0f, 8.0f, 8.0f}};
	const CoverPoint entry = CrossEntry(0.0f, 0.0f, 1.0f, 0.0f, crowd, 12.0f);
	KT1_CHECK(entry.x == -36.0f && entry.z == 0.0f);
	// as far out as the farthest footprint on that side, along the lane's own point beside the goal
	const CoverPoint back = CrossEntry(0.0f, 4.0f, -1.0f, 0.0f, {{-16.0f, -16.0f, 8.0f, 8.0f}, {24.0f, 16.0f, 8.0f, 8.0f}}, 12.0f);
	KT1_CHECK(back.x == 44.0f && back.z == 4.0f);

	// how near the goal a straight line from the mover to a point passes
	const auto passes = [](float mx, float mz, float px, float pz) {
		return std::fabs(mx * pz - mz * px) / std::sqrt((px - mx) * (px - mx) + (pz - mz) * (pz - mz));
	};
	// 400 elmos out at 20 and 40 degrees: at the stop beyond the crowd (36, 0) it misses the goal by more than a cell
	KT1_CHECK(passes(-375.9f, -136.8f, 36.0f, 0.0f) > 8.0f);
	KT1_CHECK(passes(-306.4f, -257.1f, 36.0f, 0.0f) > 8.0f);
	// from within half a cell of the near end on to the lane's point it does not
	KT1_CHECK(passes(entry.x, entry.z + 4.0f, 36.0f, 0.0f) < 8.0f);
}

KT1_CASE("COVER-TAKEN-CELL", "beside a goal another unit stands on a unit is not there by the arrival radius, in the goal's own cell it is") {
	// L23308, PROBE-MOVE3-GOROUND-GOAL-FREED: at rest 6.9 elmos short, arrival radius 8, cells of 8
	const float gx = 2193.92f, gz = 2052.0f;
	KT1_CHECK(!ThereWithin(true, true, 2187.02f, 2052.0f, gx, gz, 8.0f));
	KT1_CHECK(ThereWithin(true, false, 2187.02f, 2052.0f, gx, gz, 8.0f));   // a free goal: as before
	KT1_CHECK(ThereWithin(true, true, 2193.0f, 2054.0f, gx, gz, 8.0f));
	KT1_CHECK(!ThereWithin(false, false, 2180.0f, 2052.0f, gx, gz, 8.0f));
}

KT1_CASE("COVER-TAKEN-GOES-ON", "a unit that braked to rest beside a goal another unit stood on drives on to it; at a free goal it stays within the least distance") {
	// L23335, PROBE-MOVE3-GOROUND-GOAL-FREED: at rest 6.9 elmos short, least distance 8: it stood for good, the goal free or not
	KT1_CHECK(DrivesAgain(0.0f, 6.9f, 8.0f, true));
	KT1_CHECK(!DrivesAgain(0.0f, 6.9f, 8.0f, false));
	KT1_CHECK(DrivesAgain(0.0f, 9.0f, 8.0f, false));
	KT1_CHECK(!DrivesAgain(0.5f, 9.0f, 8.0f, true));   // still braking
}

KT1_CASE("COVER-ASKS-ORDER", "what units ask for on worker threads is done once for each, by ascending unit, whichever thread came first") {
	StepAsks asks;
	std::vector<std::thread> workers;
	for (int w = 0; w < 4; ++w)
		workers.emplace_back([&asks, w]() {
			for (int i = 99; i >= 0; --i) asks.Add(i * 4 + w);
			asks.Add(7);   // two asks of one unit
		});
	for (std::thread& w : workers) w.join();
	const std::vector<int> ids = asks.Take();
	KT1_CHECK(ids.size() == 400);
	bool ascending = true;
	for (std::size_t i = 0; i < ids.size(); ++i) ascending = ascending && ids[i] == static_cast<int>(i);
	KT1_CHECK(ascending);
	KT1_CHECK(asks.Take().empty());
}
