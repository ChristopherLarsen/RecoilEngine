/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/QueueHandling, engine-free: ord_orders.lua's waypoint step, cut point, transport clocks, ferry and
// self-destruct (LUA-FREE S12), at 30 and at 10 steps per second where a period is involved.

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/CoordinatedAttack.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/PatrolInsert.h"
#include "Game/KT1/Core/Orders/PatrolStart.h"
#include "Game/KT1/Core/Orders/GroundAttack.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/Orders/QueueRemoval.h"
#include "Game/KT1/Core/Orders/WorkLink.h"

using namespace KT1::Core::Orders;
using KT1::Core::Rate;

namespace {

WaypointParams Wp(int sps = 30) {
	Rate::SetStepsPerSecond(sps);
	return MakeWaypointParams(OrdersConfig{});
}

WaypointFacts At(float ux, float uz, float x, float z, float radius, KT1::Core::Orders::Step now) {
	WaypointFacts f;
	f.ux = ux; f.uz = uz;
	f.x = x; f.z = z;
	f.orderedX = x; f.orderedZ = z;
	f.radius = radius;
	f.vx = 1; f.vz = 0;
	f.now = now;
	return f;
}

} // namespace

KT1_RATE_CASE("ORDQ-WP-PARAMS", "the waypoint step's limits in steps at 30 and at 10") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	KT1_CHECK_EQ(p.noProgress, 3.0f * sps);
	KT1_CHECK_EQ(p.restSteps, 3.0f * sps);   // PARITY: CAiPathNavigator.cpp:1835-1858, mNoProgressTickCount > 30 at 10 ticks/s
	KT1_CHECK(std::fabs(p.restSpeed - 0.3f / sps) < 1e-7f);
	KT1_CHECK_EQ(p.arrive, 1.2f * 8);
}

KT1_CASE("ORDQ-WP-ARRIVE", "MOV-020 R1: within the radius of the ordered point the step is done") {
	const WaypointParams p = Wp();
	WaypointStep w;
	const WaypointAnswer a = RunWaypoint(w, At(5, 0, 0, 0, 9.6f, 10), p);
	KT1_CHECK(a.finished);
	KT1_CHECK(!a.setGoal);
}

KT1_RATE_CASE("ORDQ-WP-REVISIT", "03-103: returning to the same cut waypoint sets a new goal and restarts the timeout") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	WaypointStep w;
	KT1_CHECK(RunWaypoint(w, At(20, 0, 0, 0, 10, 0), p).setGoal);
	KT1_CHECK(RunWaypoint(w, At(9, 0, 0, 0, 10, 1), p).finished);
	KT1_CHECK(!w.active);
	const auto next = RunWaypoint(w, At(30, 0, 0, 0, 10, 10 * sps), p);
	KT1_CHECK(next.setGoal && !next.finished);
	KT1_CHECK(w.active && w.bestAt == 10 * sps && w.best == 30);
}

KT1_CASE("ORDQ-WP-GOAL", "a new step sets the move goal once: the radius for an advance unit, else a share of it") {
	const WaypointParams p = Wp();
	WaypointStep w;
	WaypointFacts f = At(100, 0, 0, 0, 10, 10);
	f.offset = 2;
	WaypointAnswer a = RunWaypoint(w, f, p);
	KT1_CHECK(a.setGoal && !a.finished);
	KT1_CHECK_EQ(a.goalRadius, (10.0f - 2.0f) * 0.8f);
	f.offset = 9;                                           // the floor: R * 0.4
	w = WaypointStep{};
	KT1_CHECK_EQ(RunWaypoint(w, f, p).goalRadius, 10.0f * 0.4f * 0.8f);
	f.hasAdvance = true;
	w = WaypointStep{};
	KT1_CHECK_EQ(RunWaypoint(w, f, p).goalRadius, 10.0f);
	f.now = 11;
	KT1_CHECK(!RunWaypoint(w, f, p).setGoal);              // the same point: no new goal
}

KT1_CASE("ORDQ-WP-NO-PROGRESS", "no nearer by 0.5 elmo for 3 s near the point (or 6 s anywhere) ends the step") {
	const WaypointParams p = Wp();
	WaypointStep w;
	WaypointFacts f = At(30, 0, 0, 0, 10, 0);               // within four radii
	RunWaypoint(w, f, p);
	f.now = 89;
	KT1_CHECK(!RunWaypoint(w, f, p).finished);
	f.now = 90;
	KT1_CHECK(RunWaypoint(w, f, p).finished);
	KT1_CHECK(!w.active);
	WaypointStep far;
	WaypointFacts g = At(100, 0, 0, 0, 10, 0);              // beyond four radii: twice as long
	RunWaypoint(far, g, p);
	g.now = 90;
	KT1_CHECK(!RunWaypoint(far, g, p).finished);
	g.now = 180;
	KT1_CHECK(RunWaypoint(far, g, p).finished);
}

// PARITY: faf-re CAiPathNavigator.cpp:1835-1858: more than 30 ticks (0.1 s each) without moving end the leg. The clock is
// time, not calls: the engine asks once per slow update.
KT1_RATE_CASE("ORDQ-WP-REST", "at rest without getting there: the step ends after three seconds, however often it is asked") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	for (const int every : {1, sps / 2}) {
		WaypointStep w;
		WaypointFacts f = At(1000, 0, 0, 0, 10, 0);
		f.vx = 0;
		int now = 0;
		// nearer at every call, so only the rest clause can end it
		for (; now < 20 * sps; now += every) { f.now = now; f.ux -= 1; if (RunWaypoint(w, f, p).finished) break; }
		KT1_CHECK_EQ(now, 3 * sps + every);   // the first call past three seconds
	}
}

KT1_RATE_CASE("ORDQ-WP-HELD", "order A, then Shift B: a unit its script holds short of A comes within A's radius before B starts") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	struct Row { float from, holdS; };
	// a ship 30 elmos before A while its legs come out; a gun unpacked for longer, near A and beyond four radii
	for (const Row row : {Row{30, 3.5f}, Row{30, 10.0f}, Row{100, 10.0f}}) {
		WaypointStep w;
		WaypointFacts f = At(row.from, 0, 0, 0, p.arrive, 0);
		const int letGo = static_cast<int>(row.holdS * static_cast<float>(sps));
		bool goal = false, done = false;
		for (int now = 0; now < 20 * sps && !done; ++now) {
			f.now = now;
			f.held = now < letGo;
			const float step = f.held ? 0.0f : 30.0f / static_cast<float>(sps);
			f.ux = std::max(0.0f, f.ux - step);
			f.vx = -step;
			if (now % (sps / 2) != 0) continue;   // one call per slow update
			const WaypointAnswer a = RunWaypoint(w, f, p);
			goal = goal || a.setGoal;
			done = a.finished;
			KT1_CHECK(!(done && f.held));
		}
		KT1_CHECK(goal && done);
		KT1_CHECK(f.ux <= p.arrive);
	}
}

KT1_RATE_CASE("ORDQ-WP-GAP", "a unit waiting its turn at a gap keeps its waypoint step, however long, and drives the rest") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	for (const float from : {30.0f, 100.0f}) {              // near the point, and beyond four radii
		WaypointStep w;
		WaypointFacts f = At(from, 0, 0, 0, p.arrive, 0);
		bool done = false;
		for (int now = 0; now < 40 * sps && !done; ++now) {
			f.now = now;
			const bool waits = now < 20 * sps;
			f.held = WaypointHeld({false, waits, false});
			const float step = waits ? 0.0f : 30.0f / static_cast<float>(sps);
			f.ux = std::max(0.0f, f.ux - step);
			f.vx = -step;
			if (now % (sps / 2) != 0) continue;             // one call per slow update
			done = RunWaypoint(w, f, p).finished;
			KT1_CHECK(!(done && waits));
		}
		KT1_CHECK(done && f.ux <= p.arrive);
	}
}

// PARITY: faf-re CAiPathNavigator.cpp:1835 excuses UNITSTATE_Immobile only; Buff.lua Stun calls SetStunned, which does not set it
KT1_RATE_CASE("ORDQ-WP-STUNNED", "a stun of three seconds or less keeps the waypoint step; a longer one ends it, as in the original") {
	const int sps = testCase.StepsPerSecond();
	const WaypointParams p = Wp(sps);
	struct Row { float from, stunS; bool arrives; };
	for (const Row row : {Row{30, 2.0f, true}, Row{100, 2.0f, true}, Row{30, 5.0f, false}, Row{100, 5.0f, false}}) {
		WaypointStep w;
		WaypointFacts f = At(row.from, 0, 0, 0, p.arrive, 0);
		const int stun = static_cast<int>(row.stunS * static_cast<float>(sps));
		bool done = false;
		int now = 0;
		for (; now < 20 * sps && !done; ++now) {
			f.now = now;
			const bool stunned = now < stun;
			f.held = WaypointHeld({false, false, stunned});
			const float step = stunned ? 0.0f : 30.0f / static_cast<float>(sps);
			f.ux = std::max(0.0f, f.ux - step);
			f.vx = -step;
			if (now % (sps / 2) == 0) done = RunWaypoint(w, f, p).finished;
		}
		KT1_CHECK(done);
		KT1_CHECK_EQ(f.ux <= p.arrive, row.arrives);
		if (!row.arrives) KT1_CHECK(now > 3 * sps && now <= 4 * sps);   // after the three seconds, not before
	}
}

KT1_CASE("ORDQ-WP-HELD-CLOCK", "let go and then stuck: the time limits count from the release") {
	const WaypointParams p = Wp();
	WaypointStep w;
	WaypointFacts f = At(30, 0, 0, 0, 10, 0);
	f.vx = 0;
	f.held = true;
	for (f.now = 0; f.now <= 300; f.now += 15) KT1_CHECK(!RunWaypoint(w, f, p).finished);
	f.held = false;
	f.now = 315;
	KT1_CHECK(!RunWaypoint(w, f, p).finished);
	f.now = 315 + 89;
	KT1_CHECK(!RunWaypoint(w, f, p).finished);
	f.now = 315 + 90;
	KT1_CHECK(RunWaypoint(w, f, p).finished);
}

KT1_CASE("ORDQ-GOALCELL", "records match the stopping point within 1e-3; the oldest goes past the cap") {
	std::vector<GoalCellRecord> recs;
	for (int i = 0; i < 34; ++i) AddGoalCell(recs, GoalCellRecord{static_cast<float>(i), 0, static_cast<float>(i) + 100, 0, 0}, 32);
	KT1_CHECK_EQ(static_cast<int>(recs.size()), 32);
	GoalCellRecord r;
	KT1_CHECK(!FindGoalCell(recs, 0, 0, 1e-3f, r));         // removed
	KT1_CHECK(FindGoalCell(recs, 5.0005f, 0, 1e-3f, r));
	KT1_CHECK_EQ(r.x, 105.0f);
}

KT1_CASE("ORDQ-CUT-POINT", "UnitCmdDone: a cut move gets a step, to the ordered point for advance units") {
	const WaypointParams p = Wp();
	std::vector<GoalCellRecord> recs = {GoalCellRecord{50, 50, 60, 7, 60}};
	MoveDoneFacts f;
	f.ux = 0; f.uz = 0;
	f.x = 50; f.y = 3; f.z = 50;
	f.radius = 9.6f;
	WaypointDue due;
	KT1_CHECK(PlanWaypointStep(f, recs, p, due));
	KT1_CHECK(due.x == 50 && due.y == 3 && due.z == 50);    // the rest point
	f.toOrdered = true;
	due = WaypointDue{};
	KT1_CHECK(PlanWaypointStep(f, recs, p, due));
	KT1_CHECK(due.x == 60 && due.y == 7 && due.z == 60);    // the ordered point
	f.ux = 58; f.uz = 58;                                   // within R of the ordered point: no step
	KT1_CHECK(!PlanWaypointStep(f, recs, p, due));
	f.ux = 0; f.uz = 0;
	f.internal = true;
	KT1_CHECK(!PlanWaypointStep(f, recs, p, due));
	f.internal = false;
	f.ownMove = true;                                       // the fork's move type: only with more moves queued
	KT1_CHECK(!PlanWaypointStep(f, recs, p, due));
	f.moreMoves = true;
	KT1_CHECK(PlanWaypointStep(f, recs, p, due));
	f.failed = true;                                        // it could not get there: the queued move starts at once
	due = WaypointDue{};
	KT1_CHECK(!PlanWaypointStep(f, recs, p, due) && !due.active);
}

// L23269: a tank passed its corner at (400, 0) in the goal's cell, 4.1 elmos from the point with an arrival radius of 4
KT1_CASE("ORDQ-CELL-ENDS", "a move that ended in its goal's cell is not sent back to the point; one that ended outside is") {
	const WaypointParams p = Wp();
	MoveDoneFacts f;
	f.ownMove = f.moreMoves = true;
	f.x = 400; f.radius = 4;
	f.ux = 398.9f; f.uz = 3.96f;
	WaypointDue due;
	KT1_CHECK(!PlanWaypointStep(f, {}, p, due) && !due.active);
	f.uz = 4.5f;
	KT1_CHECK(PlanWaypointStep(f, {}, p, due) && due.active);
	WaypointStep w;
	KT1_CHECK(!RunWaypoint(w, At(398.9f, 4.5f, 400, 0, 4, 10), p).finished);
	KT1_CHECK(RunWaypoint(w, At(398.9f, 3.96f, 400, 0, 4, 11), p).finished);
	KT1_CHECK(!w.active);
}

KT1_CASE("ORDQ-FAILED-MOVE", "a move counts as failed by its tag while it is finished, and an order finished inside that does not") {
	KT1_CHECK(!FailedMove::Is(7));
	{
		const FailedMove failed(7);
		KT1_CHECK(FailedMove::Is(7) && !FailedMove::Is(8));
		{
			const FailedMove next(8);
			KT1_CHECK(FailedMove::Is(7) && FailedMove::Is(8));
		}
		KT1_CHECK(FailedMove::Is(7) && !FailedMove::Is(8));
	}
	KT1_CHECK(!FailedMove::Is(7));
}

KT1_RATE_CASE("ORDQ-LOAD-CLOCK", "ORD-007 R1: the load waits load_s from the first ask, half a slow update less from the order") {
	const int sps = testCase.StepsPerSecond();
	Rate::SetStepsPerSecond(sps);
	const TransportParams p = MakeTransportParams(OrdersConfig{});
	KT1_CHECK_EQ(p.askHalf, (sps == 30) ? 7 : 2);
	const float loadS = 2.5f;
	GateClock g;
	const int need = static_cast<int>(std::ceil(loadS * sps - 1e-6f));
	for (int f = 100; f < 100 + need; ++f) KT1_CHECK(!AskLoad(g, 7, f, f, loadS, p));
	KT1_CHECK(AskLoad(g, 7, 100 + need, 100 + need, loadS, p));
	KT1_CHECK(!g.active);
	GateClock h;                                            // from the order: started earlier, half the slow update off
	KT1_CHECK(!AskLoad(h, 7, 200, 190, loadS, p));
	KT1_CHECK(h.fromOrder);
	KT1_CHECK(AskLoad(h, 7, 190 + need - p.askHalf, 190, loadS, p));
}

KT1_CASE("ORDQ-LOAD-GAP", "a gate not asked for over a second, or asked about another unit, starts again") {
	Rate::SetStepsPerSecond(30);
	const TransportParams p = MakeTransportParams(OrdersConfig{});
	GateClock g;
	AskLoad(g, 7, 100, 100, 2.5f, p);
	AskLoad(g, 7, 131, 131, 2.5f, p);                       // 31 steps later: restarted
	KT1_CHECK_EQ(g.start, 131);
	AskLoad(g, 8, 132, 132, 2.5f, p);                       // another unit
	KT1_CHECK_EQ(g.cargo, 8);
	KT1_CHECK_EQ(g.start, 132);
}

KT1_CASE("ORDQ-UNLOAD-INTERVAL", "G0-TRANSPORT-LOAD v3: the first unit waits unload_s, each next one the interval") {
	Rate::SetStepsPerSecond(30);
	const TransportParams p = MakeTransportParams(OrdersConfig{});
	GateClock g;
	int f = 0;
	while (!AskUnload(g, 1, f, f > 0 ? 0 : f, 1.0f, 0.5f, p)) ++f;
	KT1_CHECK_EQ(f, 30);
	KT1_CHECK_EQ(g.setDown, 1);
	const int first = f;
	++f;
	while (!AskUnload(g, 2, f, 0, 1.0f, 0.5f, p)) ++f;      // another unit, same gate
	KT1_CHECK_EQ(f - first, 15);
	KT1_CHECK_EQ(g.setDown, 2);
}

KT1_CASE("ORDQ-UNLOAD-TOGETHER", "a transport that unloads all at once lets every rider go in one step, with and without times of its own") {
	Rate::SetStepsPerSecond(30);
	OrdersConfig c;
	TransportCode slow;
	slow.code = "SLOW";
	slow.unload_interval_s = 1.0f;
	c.transport.codes.push_back(slow);
	const TransportParams p = MakeTransportParams(c);
	for (const int row : {-1, 0}) {                         // the common times (no interval), and a code with 1 s
		DefFacts d;
		d.transportRow = row;
		d.Set(DefFlag::UnloadAll, true);
		const TransportTimes t = TimesFor(c, d);
		KT1_CHECK_EQ(t.intervalS, 0.0f);
		GateClock g;
		int f = 0;
		while (!AskUnload(g, 1, f, 0, t.unloadS, t.intervalS, p)) ++f;
		KT1_CHECK(f > 0);                                     // the first waits the descent
		for (int rider = 2; rider <= 28; ++rider) KT1_CHECK(AskUnload(g, rider, f, f, t.unloadS, t.intervalS, p));
		KT1_CHECK_EQ(g.setDown, 28);
	}
	TransportTimes handed;
	handed.intervalS = 1.0f;
	DefFacts plain;
	SetDownTogether(handed, plain);
	KT1_CHECK_EQ(handed.intervalS, 1.0f);                   // any other transport keeps its own
	plain.Set(DefFlag::UnloadAll, true);
	SetDownTogether(handed, plain);
	KT1_CHECK_EQ(handed.intervalS, 0.0f);
	handed.intervalS = 1.0f;                                // a def with an interval of its own (the design set) keeps it
	plain.Set(DefFlag::UnloadPaced, true);
	SetDownTogether(handed, plain);
	KT1_CHECK_EQ(handed.intervalS, 1.0f);
}

KT1_CASE("ORDQ-HOLD", "ORD-007 R2: the set-down hold lasts drop_hold_s of asking in a row, then lets go") {
	Rate::SetStepsPerSecond(30);
	const TransportParams p = MakeTransportParams(OrdersConfig{});
	HoldClock h;
	KT1_CHECK(Holding(h, 0, p.dropHold, p));
	for (int f = 1; f < 90; ++f) KT1_CHECK(Holding(h, f, p.dropHold, p));   // asked every step
	KT1_CHECK(!Holding(h, 90, p.dropHold, p));
	KT1_CHECK(Holding(h, 200, p.dropHold, p));             // a pause over a second: a new hold
	KT1_CHECK(OffDropPoint(10, 0, 0, 0, 9.6f));
	KT1_CHECK(!OffDropPoint(9, 0, 0, 0, 9.6f));
}

KT1_CASE("ORDQ-ORDER-CLOCK", "UnitCommand: the pickup's clock survives its hand-over; a queued order keeps the old clock") {
	OrderClock c;
	NoteTransportOrder(c, ClockKind::Load, 10, true, false);
	NoteTransportOrder(c, ClockKind::Load, 12, false, false);
	KT1_CHECK(c.given == 10 && c.pickup);
	NoteTransportOrder(c, ClockKind::Unload, 20, false, true);
	KT1_CHECK(c.kind == ClockKind::Load);
	NoteTransportOrder(c, ClockKind::Unload, 21, false, false);
	KT1_CHECK(c.kind == ClockKind::Unload && c.given == 21);
	KT1_CHECK_EQ(OrderStart(c, ClockKind::Unload, 30, true), 21);
	KT1_CHECK_EQ(OrderStart(c, ClockKind::Unload, 30, false), 30);
	KT1_CHECK_EQ(OrderStart(c, ClockKind::Load, 30, true), 30);
}

KT1_CASE("ORDQ-TIMES", "a transport code's own times win; -1 takes the common value") {
	OrdersConfig c;
	TransportCode code;
	code.code = "AIRT";
	code.load_s = 1.5f;
	code.unload_interval_s = 0.25f;
	c.transport.codes.push_back(code);
	DefFacts d;
	d.transportRow = 0;
	const TransportTimes t = TimesFor(c, d);
	KT1_CHECK_EQ(t.loadS, 1.5f);
	KT1_CHECK_EQ(t.unloadS, c.transport.unload_s);
	KT1_CHECK_EQ(t.intervalS, 0.25f);
	KT1_CHECK_EQ(t.dropAccuracy, c.transport.drop_accuracy_mu * 8);
	DefFacts none;
	KT1_CHECK_EQ(TimesFor(c, none).intervalS, -1.0f);
}

KT1_CASE("ORDQ-FERRY-WAIT", "ORD-007 R4: arrivals in order of arrival step, then id; leavers drop out") {
	FerryRoute r;
	const std::vector<UnitId> a = {5, 9};
	NoteWaiting(r, a, 10);
	const std::vector<UnitId> b = {3, 5, 9};
	NoteWaiting(r, b, 12);
	KT1_CHECK(r.waiting == std::vector<UnitId>({5, 9, 3}));
	KT1_CHECK_EQ(r.lastArrival, 12);
	const std::vector<UnitId> c = {3, 9};
	NoteWaiting(r, c, 13);
	KT1_CHECK(r.waiting == std::vector<UnitId>({9, 3}));
}

KT1_RATE_CASE("ORDQ-FERRY-TRIP", "a trip: busy while ordered, unload again with cargo, done when all are set down") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	KT1_CHECK_EQ(p.period, testCase.StepsPerSecond() / 2);
	FerryRoute r;
	r.lastLoad = 100;   // UI-GAP-024 v4 R7: from the last unit loaded
	KT1_CHECK(!LeaveDue(r, 0, true, 500, p));
	KT1_CHECK(LeaveDue(r, 1, true, 101, p));
	KT1_CHECK(!LeaveDue(r, 1, false, 100 + static_cast<int>(p.leaveDelay) - 1, p));
	KT1_CHECK(LeaveDue(r, 1, false, 100 + static_cast<int>(p.leaveDelay), p));
	const std::vector<UnitId> carried = {4, 6};
	BeginTrip(r, carried, 200);
	KT1_CHECK(CheckTrip(r, false, 2) == TripState::Busy);
	KT1_CHECK(CheckTrip(r, true, 2) == TripState::Unload);
	KT1_CHECK(CheckTrip(r, true, 0) == TripState::Done);
	KT1_CHECK(ReturnNeeded(33, 0, 0, 0, p));
	KT1_CHECK(!ReturnNeeded(32, 0, 0, 0, p));
}

KT1_RATE_CASE("ORDQ-SELFD", "ORD-010 R4: the unit dies the delay later, rounded to a step") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	KT1_CHECK_EQ(SelfDestructAt(100, 5.0f), 100 + 5 * testCase.StepsPerSecond());
	KT1_CHECK_EQ(SelfDestructAt(0, 0.25f), testCase.StepsPerSecond() == 30 ? 8 : 3);
}

KT1_RATE_CASE("ORDQ-SELFD-NEXT", "ORD-010 v10 R4: toggle, instant unit, and kill-selected now") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	KT1_CHECK_EQ(SelfDestructNext(NO_STEP, 100, 5.0f, false, false), SelfDestructAt(100, 5.0f));   // starts
	KT1_CHECK_EQ(SelfDestructNext(250, 100, 5.0f, false, false), NO_STEP);                       // again: cancels
	KT1_CHECK_EQ(SelfDestructNext(NO_STEP, 100, 5.0f, true, false), 100);                        // instant flag
	KT1_CHECK_EQ(SelfDestructNext(NO_STEP, 100, 5.0f, false, true), 100);                        // kill-selected
	KT1_CHECK_EQ(SelfDestructNext(250, 100, 5.0f, false, true), 100);                            // also when counting down
}

KT1_RATE_CASE("ORDQ-SELFD-REISSUE", "ORD-010 v11 R4 (PARITY: the original's toggle): cancel at 3 s, reissue at 4 s, death at 9 s") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const Step sps = testCase.StepsPerSecond();
	SelfDestructBatch b;
	Step at = SelfDestructToggle(b, 1, 0, NO_STEP, 0, 5.0f, false).at(0).second;
	KT1_CHECK_EQ(at, 5 * sps);
	const auto cancel = SelfDestructToggle(b, 1, 0, at, 3 * sps, 5.0f, false);
	KT1_CHECK_EQ(cancel.size(), size_t{1});
	KT1_CHECK_EQ(cancel.at(0).second, NO_STEP);
	at = SelfDestructToggle(b, 1, 0, NO_STEP, 4 * sps, 5.0f, false).at(0).second;
	KT1_CHECK_EQ(at, 9 * sps);                                                                   // the full delay again
}

KT1_RATE_CASE("ORDQ-SELFD-BATCH", "ORD-010 v11 R4 (PARITY: the original's toggle): a selection with any unit counting down only cancels those") {
	SelfDestructBatch b;
	// units 1 and 3 idle, 2 counting down (at 300), handed out in id order in one step: 1 starts, then 2 turns the order into a
	// cancel that also stops 1; 3 does not start
	auto w = SelfDestructToggle(b, 1, 0, NO_STEP, 100, 5.0f, false);
	KT1_CHECK_EQ(w.size(), size_t{1});
	KT1_CHECK(w.at(0).second != NO_STEP);
	w = SelfDestructToggle(b, 2, 0, 300, 100, 5.0f, false);
	KT1_CHECK_EQ(w.size(), size_t{2});
	KT1_CHECK_EQ(w.at(0).first, UnitId{1});
	KT1_CHECK_EQ(w.at(0).second, NO_STEP);
	KT1_CHECK_EQ(w.at(1).first, UnitId{2});
	KT1_CHECK_EQ(w.at(1).second, NO_STEP);
	KT1_CHECK(SelfDestructToggle(b, 3, 0, NO_STEP, 100, 5.0f, false).empty());
	// another counting unit later in the same order is cancelled too
	w = SelfDestructToggle(b, 4, 0, 280, 100, 5.0f, false);
	KT1_CHECK_EQ(w.size(), size_t{1});
	KT1_CHECK_EQ(w.at(0).second, NO_STEP);
	// the next step, or another team, is a new order: an idle unit starts
	KT1_CHECK_EQ(SelfDestructToggle(b, 3, 0, NO_STEP, 101, 5.0f, false).size(), size_t{1});
	KT1_CHECK_EQ(SelfDestructToggle(b, 5, 1, NO_STEP, 101, 5.0f, false).size(), size_t{1});
	// all idle: every unit starts; the same unit twice in one order changes nothing
	SelfDestructBatch c;
	KT1_CHECK_EQ(SelfDestructToggle(c, 1, 0, NO_STEP, 50, 5.0f, false).size(), size_t{1});
	w = SelfDestructToggle(c, 2, 0, NO_STEP, 50, 5.0f, true);   // kept: the check holds a reference to what it compares
	KT1_CHECK_EQ(w.at(0).second, Step{50});   // instant flag
	KT1_CHECK(SelfDestructToggle(c, 1, 0, 200, 50, 5.0f, false).empty());
}

namespace {

using K = FerryAction::Kind;

// a cargo system that takes the first `room` waiting units
class FakeWorld final : public FerryWorld {
public:
	int room = 0;
	bool full = false;
	std::vector<UnitId> carriedNow;   // not set down
	bool SetDown(UnitId u) const override {
		return std::find(carriedNow.begin(), carriedNow.end(), u) == carriedNow.end();
	}
	void SelectLoad(std::span<const UnitId> waiting, std::vector<UnitId>& taken, std::vector<UnitId>& left) const override {
		taken.clear(); left.clear();
		for (const UnitId u : waiting) (static_cast<int>(taken.size()) < room ? taken : left).push_back(u);
	}
	bool Full() const override { return full; }
};

} // namespace

KT1_RATE_CASE("ORDQ-FERRY-PLAN-LOAD", "on mode: one load each in the waiting order, queued after the first; none while loading") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	FakeWorld w;
	w.room = 2;
	std::vector<FerryAction> out;
	const std::vector<UnitId> g1 = {9};
	FerryFacts f;
	f.x = p.waitDistance;   // at its wait spot (R7: the first load waits for it)
	f.guarding = g1;
	f.frontIsLoad = true;   // loading: nothing yet
	PlanFerry(r, f, w, 10, p, out);
	KT1_CHECK(out.empty());
	const std::vector<UnitId> g2 = {3, 7, 9};
	f.guarding = g2;
	f.frontIsLoad = false;
	PlanFerry(r, f, w, 20, p, out);   // 9 arrived first: waiting is arrival step, then id
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0] == (FerryAction{K::Load, 9, 0, false}));
	KT1_CHECK(out[1] == (FerryAction{K::Load, 3, 0, true}));
}

KT1_RATE_CASE("ORDQ-FERRY-PLAN-LEAVE", "on mode: note the refused, begin the trip, then the set-down; one unit at the end point") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	FakeWorld w;
	w.full = true;
	std::vector<FerryAction> out;
	const std::vector<UnitId> g = {5, 8};
	const std::vector<UnitId> cargo = {4};
	FerryFacts f;
	f.guarding = g;
	f.carried = cargo;
	PlanFerry(r, f, w, 40, p, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0] == (FerryAction{K::NoteRefused, NO_UNIT, 2, false}));
	KT1_CHECK(out[1] == (FerryAction{K::Unload, NO_UNIT, 1, false}));
	KT1_CHECK(r.onTrip);
	KT1_CHECK_EQ(r.leftAt, 40);
	f.queueEmpty = false;   // on the way: nothing
	PlanFerry(r, f, w, 50, p, out);
	KT1_CHECK(out.empty());
	f.queueEmpty = true;    // arrived with cargo, no order: the set-down again
	PlanFerry(r, f, w, 60, p, out);
	KT1_CHECK(out.size() == 1 && out[0] == (FerryAction{K::Unload, NO_UNIT, 1, false}));
}

KT1_RATE_CASE("ORDQ-FERRY-REMAINING-ROOM", "13-032: a partial load leaves after boarding when nobody else fits, then returns for the queue") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	FakeWorld w;   // room for smaller units only: Full is false, SelectLoad takes nobody
	std::vector<FerryAction> out;
	const std::vector<UnitId> waiting = {9}, cargo = {4};
	FerryFacts f;
	f.x = p.waitDistance;
	f.guarding = waiting;
	f.carried = cargo;
	PlanFerry(r, f, w, 10, p, out);
	KT1_CHECK(out.empty());
	const Step ready = 10 + static_cast<Step>(p.leaveDelay) + 1;
	f.boarding = 1;
	PlanFerry(r, f, w, ready, p, out);
	KT1_CHECK(out.empty());
	f.boarding = 0;
	PlanFerry(r, f, w, ready + 1, p, out);
	KT1_CHECK(out.size() == 2 && out.back().kind == K::Unload && r.onTrip && r.waiting == waiting);
	f.carried = {};
	w.room = 1;
	PlanFerry(r, f, w, ready + 2, p, out);
	KT1_CHECK(!out.empty() && out.back().kind == K::Load && out.back().unit == 9);
}

KT1_RATE_CASE("ORDQ-FERRY-PLAN-VIA", "a route with points: the drop flies them first, and back through them after (PARITY: faf-re CUnitFerryTask)") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	r.via = {500, 0, 0};
	const std::vector<UnitId> trip = {4};
	BeginTrip(r, trip, 100);
	FakeWorld w;
	std::vector<FerryAction> out;
	FerryFacts f;
	f.x = 1000; f.z = 0;
	PlanFerry(r, f, w, 200, p, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0] == (FerryAction{K::Stop, 4, 0, false}));
	KT1_CHECK(out[1] == (FerryAction{K::Return, NO_UNIT, 0, false}));
	KT1_CHECK(!r.onTrip && r.trip.empty());
}

KT1_RATE_CASE("ORDQ-FERRY-PLAN-DONE", "on mode: stop each trip unit set down, then go back to the marker") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	const std::vector<UnitId> trip = {4, 6, 11};
	BeginTrip(r, trip, 100);
	FakeWorld w;
	w.carriedNow = {6};     // still carried: no stop
	std::vector<FerryAction> out;
	FerryFacts f;
	f.x = 1000; f.z = 0;
	PlanFerry(r, f, w, 200, p, out);
	KT1_CHECK_EQ(out.size(), size_t(3));
	KT1_CHECK(out[0] == (FerryAction{K::Stop, 4, 0, false}));
	KT1_CHECK(out[1] == (FerryAction{K::Stop, 11, 0, false}));
	KT1_CHECK(out[2] == (FerryAction{K::MoveBack, NO_UNIT, 0, false}));
	KT1_CHECK(!r.onTrip && r.trip.empty());
	f.x = p.waitDistance;   // at its wait spot beside the marker (UI-GAP-024 R6): nothing
	PlanFerry(r, f, w, 210, p, out);
	KT1_CHECK(out.empty());
}

KT1_RATE_CASE("ORDQ-SELFD-DUE", "on mode: due units ascending and cleared; later and unknown ones kept") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	for (const UnitId u : {12, 3, 7, 20}) {
		const auto slot = s.Track(u, 1);
		s.selfDestruct[slot] = (u == 20) ? 500 : 100;
		s.selfDestructUnits.Insert(u);
	}
	std::vector<UnitId> due;
	const auto kill = [&due](UnitId u) { due.push_back(u); };
	KillDueSelfDestructs(s, 100, [](UnitId u) { return u != 7; }, kill);
	KT1_CHECK((due == std::vector<UnitId>{3, 12}));
	KT1_CHECK(s.selfDestructUnits.Contains(7) && s.selfDestructUnits.Contains(20));
	KT1_CHECK(!s.selfDestructUnits.Contains(3));
	KT1_CHECK_EQ(s.selfDestruct[s.SlotOf(3)], NO_STEP);
	due.clear();
	KillDueSelfDestructs(s, 99, [](UnitId) { return true; }, kill);
	KT1_CHECK(due.empty());
}

KT1_RATE_CASE("ORDQ-SELFD-DUE-DURING", "on mode: what a kill does to a later unit's countdown holds in the same pass") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	for (const UnitId u : {3, 8, 12, 15, 20}) {
		const auto slot = s.Track(u, 1);
		s.selfDestruct[slot] = 100;
		s.selfDestructUnits.Insert(u);
	}
	std::vector<UnitId> killed;
	KillDueSelfDestructs(s, 100, [](UnitId) { return true; }, [&](UnitId u) {
		killed.push_back(u);
		if (u != 3) return;
		KT1_CHECK(!s.selfDestructUnits.Contains(3));            // cleared before the kill
		s.selfDestruct[s.SlotOf(8)] = NO_STEP;                  // stopped
		s.selfDestructUnits.Erase(8);
		s.selfDestruct[s.SlotOf(12)] = 500;                     // counted anew
		s.Forget(15);                                           // gone
		KT1_CHECK_EQ(s.selfDestruct[s.SlotOf(3)], NO_STEP);
		s.Forget(3);                                            // the dying unit: 20 moves into its slot
	});
	KT1_CHECK((killed == std::vector<UnitId>{3, 20}));
	KT1_CHECK(s.selfDestructUnits.Contains(12) && !s.selfDestructUnits.Contains(8) && !s.selfDestructUnits.Contains(15));
}

KT1_RATE_CASE("ORDQ-WP-DUE-DROPPED", "on mode: the unit and a later one dropped during its insert") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	for (const UnitId u : {3, 8, 12}) {
		const auto slot = s.Track(u, 1);
		s.waypointDue[slot].active = true;
		s.waypointUnits.Insert(u);
	}
	std::vector<UnitId> given;
	GiveDueWaypoints(s, [](UnitId) { return true; }, [&](const DueWaypoint& d) {
		given.push_back(d.unit);
		if (d.unit != 3) return;
		s.Forget(3);                                            // 12 moves into its slot
		s.Forget(8);
	});
	KT1_CHECK((given == std::vector<UnitId>{3, 12}));
	KT1_CHECK(s.waypointUnits.Empty());
}

KT1_RATE_CASE("ORDQ-WP-DUE", "on mode: active due steps ascending, each cleared; inactive ones dropped, unknown ones kept") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	for (const UnitId u : {9, 2, 5, 14}) {
		const auto slot = s.Track(u, 1);
		WaypointDue d;
		d.active = (u != 14);
		d.x = static_cast<float>(u); d.y = 1; d.z = 2;
		s.waypointDue[slot] = d;
		s.waypointUnits.Insert(u);
	}
	std::vector<DueWaypoint> due;
	GiveDueWaypoints(s, [](UnitId u) { return u != 5; }, [&due](const DueWaypoint& d) { due.push_back(d); });
	KT1_CHECK_EQ(due.size(), size_t(2));
	KT1_CHECK(due[0] == (DueWaypoint{2, 2, 1, 2}));
	KT1_CHECK(due[1] == (DueWaypoint{9, 9, 1, 2}));
	KT1_CHECK(s.waypointUnits.Contains(5) && !s.waypointUnits.Contains(14) && !s.waypointUnits.Contains(2));
	KT1_CHECK(!s.waypointDue[s.SlotOf(9)].active);
}

KT1_RATE_CASE("ORDQ-FERRY-SETDOWN", "on mode: a trip unit is stopped as it is set down; others and an idle route are not") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	FerryRoute r;
	r.active = true;
	KT1_CHECK(!StopOnSetDown(r, 4));
	const std::vector<UnitId> trip = {4, 6};
	BeginTrip(r, trip, 10);
	KT1_CHECK(StopOnSetDown(r, 6));
	KT1_CHECK(!StopOnSetDown(r, 5));
	r.active = false;
	KT1_CHECK(!StopOnSetDown(r, 6));
}

KT1_RATE_CASE("ORDQ-FERRY-PLAN-UNLOAD-N", "on mode: arrived with several aboard and no order, the area set-down again") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	const std::vector<UnitId> cargo = {4, 6, 9};
	BeginTrip(r, cargo, 10);
	FakeWorld w;
	std::vector<FerryAction> out;
	FerryFacts f;
	f.carried = cargo;
	PlanFerry(r, f, w, 20, p, out);
	KT1_CHECK(out.size() == 1 && out[0] == (FerryAction{K::Unload, NO_UNIT, 3, false}));
}

KT1_RATE_CASE("ORDQ-FERRY-PLAN-DELAY", "on mode: not full, stopped, none waiting: the trip begins leave_delay after the last load (UI-GAP-024 v4 R7)") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const FerryParams p = MakeFerryParams(OrdersConfig{});
	FerryRoute r;
	FakeWorld w;
	std::vector<FerryAction> out;
	const std::vector<UnitId> cargo = {4};
	FerryFacts f;
	f.carried = cargo;
	f.queueEmpty = true;    // stopped at its wait spot: no move back
	f.x = p.waitDistance;
	const Step last = 100;
	r.lastLoad = last;
	r.loaded = 1;
	PlanFerry(r, f, w, last + static_cast<Step>(std::ceil(p.leaveDelay)) - 1, p, out);
	KT1_CHECK(out.empty() && !r.onTrip);
	PlanFerry(r, f, w, last + static_cast<Step>(std::ceil(p.leaveDelay)), p, out);
	KT1_CHECK(out.size() == 1 && out[0] == (FerryAction{K::Unload, NO_UNIT, 1, false}));
	KT1_CHECK(r.onTrip);
}

KT1_RATE_CASE("ORDQ-WP-CANCEL", "11-073, 11-102: editing the active move cannot restore its old goal on the next frame") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	const auto slot = s.Track(8, 1);
	s.waypointUnits.Insert(8);
	s.waypointDue[slot] = WaypointDue{true, 10, 0, 15};
	s.waypointStep[slot].active = true;
	ResetWaypoint(s, 8);
	KT1_CHECK(!s.waypointStep[slot].active && !s.waypointDue[slot].active && !s.waypointUnits.Contains(8));
	int first = 10, nested = 10;
	{
		const InterruptedOrder interrupted(first);
		KT1_CHECK(InterruptedOrder<int>::Is(first) && !InterruptedOrder<int>::Is(nested));
		{ const InterruptedOrder edit(nested); KT1_CHECK(InterruptedOrder<int>::Is(nested)); }
		KT1_CHECK(InterruptedOrder<int>::Is(first));
	}
	KT1_CHECK(!InterruptedOrder<int>::Is(first));
}

KT1_RATE_CASE("ORDQ-WP-DUE-GONE", "on mode: a due unit no longer in the state is dropped from the list") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	s.waypointUnits.Insert(8);   // never tracked
	std::vector<DueWaypoint> due;
	GiveDueWaypoints(s, [](UnitId) { return true; }, [&due](const DueWaypoint& d) { due.push_back(d); });
	KT1_CHECK(due.empty() && !s.waypointUnits.Contains(8));
}

KT1_RATE_CASE("ORDQ-WP-DUE-DURING", "on mode: a point set during the insert goes with the entry; one for a later unit is read at its visit") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	State s;
	s.Init(32, 2, 1024.0f, 1024.0f, OrdersConfig{});
	const auto set = [&s](UnitId u, float x) {
		const auto slot = s.Track(u, 1);
		WaypointDue d;
		d.active = true;
		d.x = x;
		s.waypointDue[slot] = d;
		s.waypointUnits.Insert(u);
	};
	set(3, 10);
	set(8, 20);
	std::vector<DueWaypoint> given;
	GiveDueWaypoints(s, [](UnitId) { return true; }, [&](const DueWaypoint& d) {
		given.push_back(d);
		if (d.unit == 3) { set(3, 11); set(8, 21); set(5, 31); }
	});
	KT1_CHECK_EQ(given.size(), size_t(2));
	KT1_CHECK(given[0] == (DueWaypoint{3, 10, 0, 0}));
	KT1_CHECK(given[1] == (DueWaypoint{8, 21, 0, 0}));
	KT1_CHECK(!s.waypointUnits.Contains(3) && !s.waypointDue[s.SlotOf(3)].active);
	KT1_CHECK(!s.waypointUnits.Contains(8));
	KT1_CHECK(s.waypointUnits.Contains(5) && s.waypointDue[s.SlotOf(5)].active);   // new during the pass: next call
}

KT1_CASE("ORDERS-PATROL-INSERT", "a queued patrol point goes in front of the oldest entry while patrolling (11-024)") {
	using KT1::Core::Orders::PatrolInsertIndex;
	// rotated loop: internal fight step (new tag), points 2 and 3, then point 1 (oldest, kept its tag at the rotation)
	const std::vector<uint32_t> rotated{40, 12, 13, 11};
	KT1_CHECK(PatrolInsertIndex(rotated, true) == 3);
	KT1_CHECK(PatrolInsertIndex(rotated, false) == -1);
	// not rotated yet: the oldest is in front, so append
	const std::vector<uint32_t> fresh{11, 12, 13};
	KT1_CHECK(PatrolInsertIndex(fresh, true) == -1);
	KT1_CHECK(PatrolInsertIndex(std::vector<uint32_t>{11}, true) == -1);
}

KT1_CASE("ORDERS-PATROL-INTERRUPTED", "11-024: a temporary action over a patrol leg keeps the loop insertion point") {
	auto prefix = ScanPatrol(PatrolPrefix::Searching, false, false, true);
	KT1_CHECK(prefix == PatrolPrefix::Searching);
	prefix = ScanPatrol(prefix, false, true, true);
	KT1_CHECK(prefix == PatrolPrefix::Active);
	// Temporary action, internal leg, remaining points, start, queued move.
	const std::vector<uint32_t> tags{0, 0, 12, 13, 11, 0};
	KT1_CHECK_EQ(PatrolInsertIndex(tags, prefix == PatrolPrefix::Active), 4);
	KT1_CHECK_EQ(PatrolInsertIndex(std::vector<uint32_t>{0, 0}, true), -1);
	// An ordinary move followed by a future patrol is still an append.
	prefix = ScanPatrol(PatrolPrefix::Searching, false, false, false);
	KT1_CHECK(ScanPatrol(prefix, true, false, false) == PatrolPrefix::Other);
}

KT1_CASE("ORDERS-EDIT-BUILD", "10-057: editing a queued site preserves the active build, removing the active site releases it") {
	std::deque<int> q{-17, -22, -33};
	const auto ignore = [](int) {};
	KT1_CHECK(!RemoveQueued(q, [](int id) { return id == -22; }, ignore));
	KT1_CHECK(q == (std::deque<int>{-17, -33}));
	KT1_CHECK(!RemoveQueued(q, [](int id) { return id == -22; }, ignore));
	KT1_CHECK(RemoveQueued(q, [](int id) { return id == -17; }, ignore));
	q.pop_front();
	KT1_CHECK(q == std::deque<int>{-33});
}

KT1_CASE("ORDERS-NAV-CANCEL", "11-073: stop when deletion leaves no destination or a wait, keep a following move") {
	std::deque<int> q{10, 11, 12, 13};
	const auto wait = [](int id) { return id == 12; };
	const auto ignore = [](int) {};
	KT1_CHECK(!StopOnRemoval(q, wait));
	KT1_CHECK(RemoveQueued(q, [](int id) { return id == 10 || id == 11; }, ignore));
	KT1_CHECK(StopOnRemoval(q, wait));
	q.pop_front();
	q.pop_front();
	KT1_CHECK(RemoveQueued(q, [](int id) { return id == 13; }, ignore));
	KT1_CHECK(StopOnRemoval(q, wait));
}

KT1_CASE("ORDERS-REMOVE-MULTI", "11-026: a single edit removes all selected tail orders before the active one completes") {
	std::deque<int> q{1, 2, 3, 4, 5};
	std::vector<int> seen;
	const auto record = [&](int id) { seen.push_back(id); };
	const bool head = RemoveQueued(q, [](int id) { return id == 1 || id == 2 || id == 4; }, record);
	KT1_CHECK(head && seen == (std::vector<int>{1, 2, 4}));
	KT1_CHECK(q == (std::deque<int>{1, 3, 5}));
	q.pop_front(); // FinishCommand now starts 3, never 2
	KT1_CHECK(!RemoveQueued(q, [](int id) { return id == 5; }, record));
	KT1_CHECK(q == std::deque<int>{3});
	KT1_CHECK(RemoveQueued(q, [](int) { return true; }, record));
	q.pop_front();
	KT1_CHECK(!RemoveQueued(q, [](int) { return true; }, record));
}

KT1_CASE("ORD-DS42-GUARD-REMOVE-CLEARS-ASSIST", "DS-000042: removing a Guard takes its leading internal assist work too") {
	// negative = internal assist step, 50 = Guard, 60 = Move, 70 = Patrol
	const auto internal = [](int id) { return id < 0; };
	const auto guard = [](int id) { return id == 50; };
	std::deque<int> q{-1, -2, 50, 60};
	KT1_CHECK(OwnedLeadOnRemoval(q, [](int id) { return id == 50; }, internal, guard) == 2);
	KT1_CHECK(OwnedLeadOnRemoval(q, [](int id) { return id == 60; }, internal, guard) == 0);   // Move removed: assist stays
	KT1_CHECK(OwnedLeadOnRemoval(q, [](int id) { return id == -1; }, internal, guard) == 0);   // step removed directly
	std::deque<int> patrol{-1, 70, 60};                                                            // Patrol is not a Guard
	KT1_CHECK(OwnedLeadOnRemoval(patrol, [](int id) { return id == 70; }, internal, guard) == 0);
	std::deque<int> idle{50, 60};                                                                  // guard only following
	KT1_CHECK(OwnedLeadOnRemoval(idle, [](int id) { return id == 50; }, internal, guard) == 0);
	std::deque<int> only{-1, -2};
	KT1_CHECK(OwnedLeadOnRemoval(only, [](int) { return true; }, internal, guard) == 0);
	// the full edit: the head is removed, so FinishCommand starts the Move next
	const bool head = RemoveQueued(q, [](int id) { return id == 50 || id == -1 || id == -2; }, [](int) {});
	KT1_CHECK(head && q == (std::deque<int>{-1, 60}));
	q.pop_front();
	KT1_CHECK(q == std::deque<int>{60});
}

KT1_CASE("ORDERS-REMOVE-REPEAT", "11-028: suppress repeat for the cancelled head only, even on immediate completion") {
	bool removing = true;
	KT1_CHECK(!RequeueFinished(true, true, removing));
	KT1_CHECK(RequeueFinished(true, true, removing));
	removing = true;
	KT1_CHECK(!RequeueFinished(false, false, removing));
	KT1_CHECK(!removing);
	KT1_CHECK(!RequeueFinished(true, false, removing));
	KT1_CHECK(!RequeueFinished(false, true, removing));
}

// ORD-004 v14 R16 (owner 2026-12-18 "Yes, loop A-B-C"): the queue the CommandAI hook builds, modelled with its two core
// rules. A factory passes its rally queue on as the player's (Doors::RallyOrder), so Move A then Shift-Patrol B, C loops
// A, B, C, A for a land unit behind its exit steps, an aircraft after launch and a ship after its dock exit (L20180, L20183).
namespace {
enum class Q { Move, Patrol };
struct Queued { Q kind; StartPoint at; };
void GiveModel(std::vector<Queued>& q, Q kind, StartPoint at, bool shift, OrderOrigin origin, StartPoint unit) {
	if (!shift) q.clear();
	if (kind == Q::Patrol) {
		const bool hasPatrol = std::any_of(q.begin(), q.end(), [](const Queued& o) { return o.kind == Q::Patrol; });
		if (AddsPatrolStart(origin, hasPatrol)) {
			const bool tail = !q.empty();
			q.push_back({Q::Patrol, PatrolStartPoint(true, tail, tail && q.back().kind == Q::Patrol, tail,
			                                         tail ? q.back().at : unit, unit)});
		}
	}
	q.push_back({kind, at});
}
std::vector<float> PatrolXs(const std::vector<Queued>& q) {
	std::vector<float> xs;
	for (const Queued& o : q) if (o.kind == Q::Patrol) xs.push_back(o.at.x);
	return xs;
}
// the factory's steps (none, or exit moves), then the rally Move A, Shift-Patrol B, C, all given as the player's
std::vector<Queued> FromFactory(int exitSteps, OrderOrigin origin) {
	std::vector<Queued> q;
	const StartPoint unit{1024, 0, 1024};
	for (int i = 0; i < exitSteps; ++i) GiveModel(q, Q::Move, {1030.0f + 10 * i, 0, 1040}, i > 0, origin, unit);
	GiveModel(q, Q::Move, {1300, 0, 1000}, exitSteps > 0, origin, unit);
	GiveModel(q, Q::Patrol, {1400, 0, 1100}, true, origin, unit);
	GiveModel(q, Q::Patrol, {1500, 0, 1000}, true, origin, unit);
	return q;
}
} // namespace

KT1_CASE("ORD-R16-RALLY-LOOP-LAND", "factory rally Move A + Shift-Patrol B, C behind two exit steps: patrol A, B, C (loops back to A)") {
	const std::vector<float> want{1300, 1400, 1500};
	KT1_CHECK(PatrolXs(FromFactory(2, OrderOrigin::Player)) == want);
}

KT1_CASE("ORD-R16-RALLY-LOOP-AIR", "factory rally for an aircraft (no queued exit step): patrol A, B, C") {
	const std::vector<float> want{1300, 1400, 1500};
	KT1_CHECK(PatrolXs(FromFactory(0, OrderOrigin::Player)) == want);
}

KT1_CASE("ORD-R16-RALLY-LOOP-NAVAL", "factory rally for a ship behind its dock exit move: patrol A, B, C") {
	const std::vector<float> want{1300, 1400, 1500};
	KT1_CHECK(PatrolXs(FromFactory(1, OrderOrigin::Player)) == want);
}

KT1_CASE("ORD-R16-RALLY-LOOP-BUG", "the L20180 fault, given as script: no A leg (B, C only); kept so the origin matters") {
	const std::vector<float> want{1400, 1500};
	KT1_CHECK(PatrolXs(FromFactory(2, OrderOrigin::Script)) == want);
}

KT1_CASE("ORD-DS135-SHIFT-SAME-TARGET", "DS-000135: Shift+Guard on an ally already guarded keeps the guard and appends") {
	KT1_CHECK(!SameTargetCancels(true, true));    // queued on the same ally: nothing is cancelled, the order is appended
	KT1_CHECK(!SameTargetCancels(true, false));   // another ally: appended as before
	KT1_CHECK(SameTargetCancels(false, true));    // a replacement (its queue is cleared first) keeps the stock match
	KT1_CHECK(!SameTargetCancels(false, false));
}

KT1_CASE("ORD-DS178-SHIFT-SAME-POINT", "DS-000178: a queued order at an earlier order's point is appended and cancels nothing; builds keep their overlap test") {
	KT1_CHECK(QueuedOrderJoins(true, false));     // Shift + ground attack, attack-move, move, teleport
	KT1_CHECK(!QueuedOrderJoins(true, true));     // a queued build on a queued site still cancels it
	KT1_CHECK(!QueuedOrderJoins(false, false));   // a replacement keeps the stock test
	KT1_CHECK(!QueuedOrderJoins(false, true));
}

KT1_CASE("ORD-DS148-QUEUE-LIMIT", "DS-000148: a unit with more than 500 queued orders refuses a Shift order, never a replacement") {
	KT1_CHECK(QueueTakesOrder(true, 0) && QueueTakesOrder(true, 500));
	KT1_CHECK(!QueueTakesOrder(true, 501) && !QueueTakesOrder(true, 5000));
	KT1_CHECK(QueueTakesOrder(false, 501));
}

KT1_CASE("ORD-PATROL-NEAR-CLICK", "DS-000005: a patrol click within 17 elmos of a queued patrol point (its start too) cancels nothing") {
	KT1_CHECK(!PatrolNearClickCancels(true, true));
	KT1_CHECK(PatrolNearClickCancels(false, false));   // other near clicks keep the stock cancel
	KT1_CHECK(PatrolNearClickCancels(true, false));    // a patrol never matches another id anyway
}

KT1_CASE("ORD-R16-UNQUEUED-AND-SOLO", "an unqueued patrol starts at the unit; a solo move adds no patrol; added points keep one loop") {
	const StartPoint unit{1024, 0, 1024};
	std::vector<Queued> q;
	GiveModel(q, Q::Patrol, {1400, 0, 1100}, false, OrderOrigin::Player, unit);
	KT1_CHECK((PatrolXs(q) == std::vector<float>{1024, 1400}));
	GiveModel(q, Q::Patrol, {1500, 0, 1000}, true, OrderOrigin::Player, unit);
	KT1_CHECK((PatrolXs(q) == std::vector<float>{1024, 1400, 1500}));
	q.clear();
	GiveModel(q, Q::Move, {1300, 0, 1000}, false, OrderOrigin::Player, unit);
	KT1_CHECK(PatrolXs(q).empty());
	KT1_CHECK(PatrolStartPoint(true, true, false, true, {1300, 0, 1000}, unit).x == 1300);
	KT1_CHECK(PatrolStartPoint(false, true, false, true, {1300, 0, 1000}, unit).x == 1024);
}

KT1_CASE("ORD-DS16-GROUP-PATROL-START", "DS-000016: a Shift group patrol with one member patrolling gives no member a start") {
	KT1_CHECK(!GroupPatrolAddsStart(true, true, false));   // idle C mixed with patrolling A/B: only Q
	KT1_CHECK(!GroupPatrolAddsStart(true, true, true));    // A/B themselves
	KT1_CHECK(GroupPatrolAddsStart(true, false, false));   // fresh group: shared start then Q
	KT1_CHECK(GroupPatrolAddsStart(false, true, true));    // unshifted replaces the queue: start then Q
}

KT1_CASE("ORD-DS16-LAST-ORDER-PATROL", "DS-000016: only a unit's last queued order counts as already patrolling, as the original") {
	using namespace KT1::Core::Orders;
	KT1_CHECK(QueueEndsInPatrol(true, true));
	KT1_CHECK(!QueueEndsInPatrol(true, false));    // patrol earlier, a move last: not patrolling, so a start is added
	KT1_CHECK(!QueueEndsInPatrol(false, false));   // empty queue
	KT1_CHECK(GroupPatrolAddsStart(true, QueueEndsInPatrol(true, false), QueueEndsInPatrol(true, false)));
	KT1_CHECK(!GroupPatrolAddsStart(true, QueueEndsInPatrol(true, true), false));
}

KT1_CASE("ORD-DS32-GROUND-ATTACK-TRIES", "DS-000032: a ground attack gives way to a queued order after AttackGroundTries shots, as FAF") {
	using namespace KT1::Core::Orders;
	KT1_CHECK(!GroundAttackDone(2, true));
	KT1_CHECK(GroundAttackDone(3, true));          // third shot with an order behind it: advance
	KT1_CHECK(!GroundAttackDone(10, false));       // a lone ground attack keeps firing
	KT1_CHECK_EQ(GroundShots(2, 7u, 7u), 2);       // same front order keeps its count
	KT1_CHECK_EQ(GroundShots(2, 7u, 8u), 0);       // a new front order starts again
}

KT1_CASE("ORD-GROUND-ATTACK-ROTATES", "OR4a: a finished ground attack goes behind the next order; alone, dropped or our own, it does not") {
	using namespace KT1::Core::Orders;
	KT1_CHECK(GroundAttackRotates(true, false, 2));
	KT1_CHECK(!GroundAttackRotates(true, false, 1));
	KT1_CHECK(!GroundAttackRotates(false, false, 2));
	KT1_CHECK(!GroundAttackRotates(true, true, 2));
}

KT1_CASE("ORD-COORD-ATTACK", "port 17-074: linked attacks hold until each of the commands has a unit that reached its order") {
	const auto holds = [](const LinkedOrder&) { return true; };
	CoordinatedAttacks book;
	KT1_CHECK(book.Empty() && !book.Wait({1, 10}, holds));                     // not linked: attacks at once
	book.Link({1, 10}, {false, {{1, 10}, {2, 20}}}, {false, {{3, 30}, {4, 40}}});
	KT1_CHECK(book.Wait({1, 10}, holds) && book.Wait({2, 20}, holds));         // the whole first command waits for the second
	KT1_CHECK(!book.Wait({3, 30}, holds) && book.Empty());                     // one unit of the second is there: all attack
	KT1_CHECK(!book.Wait({1, 10}, holds) && !book.Wait({4, 40}, holds));

	book.Link({1, 11}, {true, {{1, 11}}}, {false, {{3, 31}}});                 // the hovered attack is under way already
	KT1_CHECK(!book.Wait({3, 31}, holds));
}

KT1_CASE("ORD-COORD-GROUP", "port 17-074: a third command joins the same group; an order that is gone holds nobody up") {
	const auto holds = [](const LinkedOrder&) { return true; };
	CoordinatedAttacks book;
	book.Link({1, 10}, {false, {{1, 10}}}, {false, {{2, 20}}});
	book.Link({2, 20}, {false, {{2, 20}}}, {false, {{3, 30}}});
	KT1_CHECK(book.Groups().size() == 1 && book.Groups()[0].size() == 3);
	book.Link({1, 10}, {false, {{1, 10}}}, {false, {{3, 30}}});                // linked already: not twice
	KT1_CHECK(book.Groups()[0].size() == 3);
	KT1_CHECK(book.Wait({1, 10}, holds) && book.Wait({2, 20}, holds));
	KT1_CHECK(!book.Wait({1, 10}, [](const LinkedOrder& o) { return o.unit != 3; }));   // the third dropped its order

	book.Link({1, 12}, {false, {{1, 12}}}, {false, {{2, 22}}});
	KT1_CHECK(book.Wait({1, 12}, holds));
	book.Forget(2);                                                            // it died
	KT1_CHECK(book.Empty() && !book.Wait({1, 12}, holds));
}

namespace {
struct Linked {
	char kind;          // G guard, P patrol, F fight, R repair, M move, W wait
	uint32_t tag;
	bool internal = false;
	uint32_t works = 0;
	float at = 0;
	uint32_t Tag() const { return tag; }
	uint32_t Works() const { return works; }
	void SetWorks(uint32_t t) { works = t; }
	bool Internal() const { return internal; }
	bool Owns() const { return kind == 'G' || kind == 'P' || kind == 'F'; }
	bool Patrol() const { return kind == 'P'; }
	bool Wait() const { return kind == 'W'; }
	bool SameSpot(const Linked& o) const { return kind == 'F' && at == o.at; }
	void MoveTo(const Linked& o) { at = o.at; }
};
using Tags = std::vector<uint32_t>;
} // namespace

KT1_CASE("ORD-DS42-LINK-PATROL", "a patrol point's drive goes with its own point, not with the first point in the queue") {
	const auto pick = [](uint32_t t) { return [t](const Linked& o) { return o.tag == t; }; };
	const std::deque<Linked> q{{'R', 9, true, 1}, {'F', 8, true, 1, 100}, {'P', 2, false, 0, 200}, {'P', 3, false, 0, 300}, {'P', 1, false, 0, 100}};
	KT1_CHECK(LinkedWork(q, pick(2)).empty() && LeadIsLinked(q));      // the next point: the drive goes on
	KT1_CHECK(LinkedWork(q, pick(1)) == (Tags{9, 8}));                  // the point it drives to: drive and side job go
	std::deque<Linked> docked = q;                                      // an aircraft's own dock ahead of its drive
	docked.push_front({'D', 10});
	KT1_CHECK(LinkedWork(docked, [](const Linked& o) { return o.tag <= 3; }) == (Tags{9, 8}));
	KT1_CHECK(WorksFor(q[1]) == 1 && WorksFor(q[2]) == 2 && WorksFor(Linked{'M', 4}) == 0 && WorksFor(Linked{'R', 5, true}) == 0);
}

KT1_CASE("ORD-DS42-LINK-SITE", "a deleted building takes the reclaim it put ahead of itself along, never the player's own") {
	const auto pick = [](uint32_t t) { return [t](const Linked& o) { return o.tag == t; }; };
	std::deque<Linked> q{{'C', 9, false, 1}, {'B', 1}, {'B', 2}};
	KT1_CHECK(LinkedWork(q, pick(1)) == Tags{9} && LinkedWork(q, pick(2)).empty());
	q.push_front({'W', 11});                                            // behind a pause, and with the player's reclaim of the same rock after it
	q.push_back({'C', 12});
	KT1_CHECK(LinkedWork(q, pick(1)) == Tags{9});
	q[1].works = 0;                                                     // the player's own
	KT1_CHECK(LinkedWork(q, pick(1)).empty());
}

KT1_CASE("ORD-DS42-LINK-GUARD", "a paused builder's assist goes with its Guard; an independent repair in the same place stays") {
	const auto guard = [](const Linked& o) { return o.tag == 1; };
	std::deque<Linked> q{{'W', 4}, {'R', 2, true, 1}, {'G', 1}, {'G', 3}};
	KT1_CHECK(LinkedWork(q, guard) == Tags{2});
	q[1].works = 0;
	KT1_CHECK(LinkedWork(q, guard).empty() && !LeadIsLinked(q));
	q[1] = {'R', 2};                                                    // the player's own repair
	KT1_CHECK(LinkedWork(q, guard).empty());
}

KT1_CASE("ORD-DS42-LINK-DRAG", "a dragged patrol point takes the drive to it along; dragging another point leaves the drive") {
	const auto pick = [](uint32_t t) { return [t](const Linked& o) { return o.tag == t; }; };
	const std::deque<Linked> start{{'F', 5, true, 1, 100}, {'P', 2, false, 0, 200}, {'P', 3, false, 0, 300}, {'P', 7, false, 0, 150}, {'P', 1, false, 0, 100}};
	std::deque<Linked> q = start;                                       // 7 is the new place of 1
	KT1_CHECK(MovePatrolWork(q, pick(1)) && q[0].at == 150 && q[0].works == 7 && LinkedWork(q, pick(1)).empty());
	q = start;
	KT1_CHECK(!MovePatrolWork(q, pick(3)) && q[0].at == 100 && q[0].works == 1);
	q = start;                                                          // behind a pause it is the drive too; behind a side job it is changed for later
	q.push_front({'W', 11});
	KT1_CHECK(MovePatrolWork(q, pick(1)) && q[1].at == 150);
	q[0] = {'R', 6, true, 1};
	q[1] = start[0];
	KT1_CHECK(!MovePatrolWork(q, pick(1)) && q[0].works == 7 && q[1].at == 150);
	q = start;                                                          // the new point was refused: 3 stands before 1 and is not its new place
	q.erase(q.begin() + 3);
	KT1_CHECK(!MovePatrolWork(q, pick(1)) && q[0].at == 100 && LinkedWork(q, pick(1)) == Tags{5});
}

KT1_CASE("ORD-DS42-PATROL-REMOVE-CLEARS-RECLAIM", "DS-000042: removing a Patrol or Fight takes its leading internal reclaim/repair too") {
	// negative = internal step, 50 = Guard, 60 = Move, 70 = Patrol, 80 = Fight (owners as wired in CommandAI)
	const auto internal = [](int id) { return id < 0; };
	const auto owner = [](int id) { return id == 50 || id == 70 || id == 80; };
	std::deque<int> patrol{-1, 70, 60};
	KT1_CHECK(OwnedLeadOnRemoval(patrol, [](int id) { return id == 70; }, internal, owner) == 1);
	KT1_CHECK(OwnedLeadOnRemoval(patrol, [](int id) { return id == 60; }, internal, owner) == 0); // later Move removed: step stays
	std::deque<int> fight{-1, -2, 80};
	KT1_CHECK(OwnedLeadOnRemoval(fight, [](int id) { return id == 80; }, internal, owner) == 2);
	std::deque<int> move{-1, 60, 70};                                                              // step belongs to the Move
	KT1_CHECK(OwnedLeadOnRemoval(move, [](int id) { return id == 70; }, internal, owner) == 0);
	const bool head = RemoveQueued(patrol, [](int id) { return id == 70 || id == -1; }, [](int) {});
	KT1_CHECK(head && patrol == (std::deque<int>{-1, 60}));
	patrol.pop_front();
	KT1_CHECK(patrol == std::deque<int>{60});
}
