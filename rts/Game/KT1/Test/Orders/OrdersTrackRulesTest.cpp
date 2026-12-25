/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the move tracking's rules (MoveTracking.h), at 30 and at 10 steps per second where steps matter. The
// expected values are ord_orders.lua's.

#include <string>

#include "../KT1Test.h"
#include "OrdersTrackFake.h"

using namespace KT1::Test::Track;

namespace {
	constexpr int STEPS_FAST = KT1::Test::STEP_RATES[0];

	// a move from (100, 100) toward (900, 100), standing since step 0
	MoveTrack Standing(const TrackParams& p) {
		MoveTrack m = BeginTrack(7, 900, 100, 0, 100, 100);
		NoteGain(m, 800, 0, p);
		NoteSpeed(m, 0, 0, p);
		return m;
	}

	// the first step at which `ends` holds
	template<class F> Step FirstStep(F ends) {
		for (Step s = 0; s < 10000; ++s) {
			if (ends(s))
				return s;
		}
		return NO_STEP;
	}

	struct RedirectRow {
		const char* name;
		RedirectQuery q;
		Redirect expected;
	};

	RedirectQuery Query(bool naval, Reach verdict, float nx, float visited, float still, bool nearest = true) {
		return {naval, verdict, nearest, nx, 0, 0, 0, true, visited, still};
	}
}

KT1_RATE_CASE("ORD-TRK-PARAMS", "the thresholds in steps, as H.Every and seconds times FPS give them") {
	const bool fast = testCase.StepsPerSecond() == STEPS_FAST;
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	KT1_CHECK_EQ(p.period, fast ? 3 : 1);
	KT1_CHECK_EQ(p.refill, fast ? 30 : 10);
	KT1_CHECK_EQ(p.retryWindow, fast ? 15.0f : 5.0f);
	KT1_CHECK_EQ(p.giveUp, fast ? 150.0f : 50.0f);
	KT1_CHECK_EQ(p.aheadRecent, fast ? 120.0f : 40.0f);
	KT1_CHECK_EQ(p.stuckStill, fast ? 60.0f : 20.0f);
	KT1_CHECK_EQ(p.stuckNoGain, fast ? 75.0f : 25.0f);
	KT1_CHECK_EQ(p.stopStill, fast ? 30.0f : 10.0f);
	KT1_CHECK_EQ(p.trustStill, fast ? 30.0f : 10.0f);
	KT1_CHECK_EQ(p.refillMax, fast ? 300.0f : 100.0f);
	KT1_CHECK_EQ(p.movingSpeed, fast ? 0.1f : 0.3f);
	const float arrive = 1.2f * 8.0f;
	KT1_CHECK_EQ(p.arrive, arrive);
	KT1_CHECK_EQ(p.endSlack, arrive + 8.0f);
	KT1_CHECK_EQ(p.gain, 8.0f);
	KT1_CHECK_EQ(p.beyond, 1196.0f);
	KT1_CHECK_EQ(p.fillBudget, 16384);
	KT1_CHECK_EQ(p.tiePoints, 16);
}

KT1_RATE_CASE("ORD-TRK-PERIOD", "a pass every period, and at once while a fresh move waits") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	int due = 0;
	for (Step s = 0; s < 30; ++s)
		due += TrackingDue(s, false, p) ? 1 : 0;
	KT1_CHECK_EQ(due, testCase.StepsPerSecond() == STEPS_FAST ? 10 : 30);
	KT1_CHECK(TrackingDue(1, true, p));
}

KT1_RATE_CASE("ORD-TRK-STALE", "stuck after standing 2 s and no gain for 2.5 s, away from the goal") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const Step still = static_cast<Step>(p.stuckStill);
	const Step noGain = static_cast<Step>(p.stuckNoGain);
	MoveTrack m = Standing(p);
	KT1_CHECK_EQ(StaleDue(m, p), noGain);
	KT1_CHECK_EQ(FirstStep([&](Step s) { return IsStuck(m, 800, s, p); }), noGain);
	// a later standstill is the later of the two
	m.still = noGain;
	KT1_CHECK_EQ(StaleDue(m, p), noGain + still);
	KT1_CHECK_EQ(FirstStep([&](Step s) { return IsStuck(m, 800, s, p); }), noGain + still);
	// at the goal (arrival radius plus slack) it is never stuck
	KT1_CHECK(!IsStuck(m, p.endSlack, 10000, p));
	KT1_CHECK(IsStuck(m, p.endSlack + 0.01f, 10000, p));
	// a gain of no more than one map unit does not count
	NoteGain(m, 792, 5, p);
	KT1_CHECK_EQ(m.bestAt, 0);
	NoteGain(m, 791.9f, 5, p);
	KT1_CHECK_EQ(m.bestAt, 5);
	// moving ends the standstill; a standing unit keeps its first step
	NoteSpeed(m, p.movingSpeed, 9, p);
	KT1_CHECK_EQ(m.still, noGain);
	NoteSpeed(m, p.movingSpeed * 1.01f, 9, p);
	KT1_CHECK_EQ(m.still, NO_STEP);
	KT1_CHECK_EQ(StaleDue(m, p), NO_STEP);
	KT1_CHECK(!IsStuck(m, 800, 10000, p));
	// a skipped fill is owed first
	m = Standing(p);
	m.skipped = true;
	KT1_CHECK_EQ(StaleDue(m, p), NO_STEP);
	KT1_CHECK(!IsStuck(m, 800, 10000, p));
}

KT1_RATE_CASE("ORD-TRK-GIVEUP", "give up after give_up_time in one place; a forced stop restarts every clock") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const Step giveUp = static_cast<Step>(p.giveUp);
	MoveTrack m = BeginTrack(7, 900, 100, 0, 100, 100);
	KT1_CHECK_EQ(GiveUpDue(m, p), NO_STEP);
	KT1_CHECK(!WaitedByPosition(m, 100, 100, 3, p));
	KT1_CHECK_EQ(GiveUpDue(m, p), 3 + giveUp);
	KT1_CHECK(!WaitedByPosition(m, 107.9f, 100, 2 + giveUp, p));
	KT1_CHECK(WaitedByPosition(m, 107.9f, 100, 3 + giveUp, p));
	KT1_CHECK_EQ(m.axAt, 3);
	// 8 elmos is progress: the anchor moves
	KT1_CHECK(!WaitedByPosition(m, 108, 100, 400, p));
	KT1_CHECK_EQ(GiveUpDue(m, p), 400 + giveUp);
	m.still = 4;
	ForcedStop(m, 200, 100, 500);
	KT1_CHECK_EQ(m.still, NO_STEP);
	KT1_CHECK_EQ(m.bestAt, 500);
	KT1_CHECK_EQ(GiveUpDue(m, p), 500 + giveUp);
	KT1_CHECK(m.hasAnchor && m.ax == 200.0f && !m.hasBest);
}

KT1_RATE_CASE("ORD-TRK-MOVES", "a new track, a redirected one and the redirect's stop point") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const MoveTrack a = BeginTrack(7, 900, 100, 12, 101, 102);
	KT1_CHECK(a.active && a.hasStartPos && !a.failOnEnd && !a.hasAim);
	KT1_CHECK_EQ(a.start, 12);
	KT1_CHECK(IsOrderFill(a));
	const MoveTrack b = RedirectedTrack(8, 500, 100, 509, 100, 40, NO_STEP, 0);
	KT1_CHECK(b.failOnEnd && b.hasAim && !b.hasStartPos);
	KT1_CHECK_EQ(b.start, 40);
	KT1_CHECK_EQ(RedirectedTrack(9, 500, 100, 509, 100, 43, 40, 2).start, 40);
	MoveTrack c = b;
	c.still = 50;
	const Step end = 50 + static_cast<Step>(p.stopStill);
	KT1_CHECK(!EndsAtRedirectStop(c, 3, end - 1, p));
	KT1_CHECK(EndsAtRedirectStop(c, p.endSlack, end, p));
	KT1_CHECK(!EndsAtRedirectStop(c, p.endSlack + 0.01f, end, p));
	c.failOnEnd = false;
	KT1_CHECK(!EndsAtRedirectStop(c, 3, end, p));
	KT1_CHECK(!ShortOfGoal(500 + p.endSlack, 100, 500, 100, p));
	KT1_CHECK(ShortOfGoal(500, 118, 500, 100, p));
}

KT1_RATE_CASE("ORD-TRK-REDIRECT-TABLE", "which unreachable verdicts are acted on") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const float trust = p.trustStill;
	const Reach no = Reach::Unreachable;
	const RedirectRow rows[] = {
		{"reachable", Query(true, Reach::Reachable, 1, 1, 999), Redirect::No},
		{"undecided", Query(true, Reach::Undecided, 1, 1, 999), Redirect::No},
		{"no nearest point", Query(true, no, 1, 1, 999, false), Redirect::No},
		{"ship, any distance", Query(true, no, 3000, SQUARES, 0), Redirect::Yes},
		{"land, at the near limit", Query(false, no, 128, SQUARES, 0), Redirect::Yes},
		{"land, far and moving", Query(false, no, 129, SQUARES, 0), Redirect::No},
		{"land, far and standing", Query(false, no, 129, SQUARES, trust), Redirect::Yes},
		{"land, far, not long enough", Query(false, no, 129, SQUARES, trust - 1), Redirect::No},
		{"land, far, small fill", Query(false, no, 129, 16, 0), Redirect::IfBoxed},
		{"land, far, fill one over", Query(false, no, 129, 17, 0), Redirect::No},
	};
	for (const RedirectRow& row: rows)
		KT1_CHECK_MSG(RedirectUnreachable(row.q, p) == row.expected, std::string("redirect: ") + row.name);
	RedirectQuery uncounted = Query(false, no, 129, 0, 0);
	uncounted.hasVisited = false;
	KT1_CHECK(RedirectUnreachable(uncounted, p) == Redirect::No);
}

KT1_RATE_CASE("ORD-TRK-VERDICTS", "the stale fill, the tie tolerance and the engine's dropped move") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const float e = p.endSlack;
	KT1_CHECK(StaleIfNotBoxed(100, 100, true, 100 + e, 100, 900, 100, e));
	KT1_CHECK(!StaleIfNotBoxed(100, 100, false, 100, 100, 900, 100, e));
	KT1_CHECK(!StaleIfNotBoxed(100, 100, true, 120, 100, 900, 100, e));
	KT1_CHECK(!StaleIfNotBoxed(100, 100, true, 100, 100, 100 + e, 100, e));
	KT1_CHECK(TieNear(11, 0, 0, 0, 10, 1));
	KT1_CHECK(!TieNear(11.01f, 0, 0, 0, 10, 1));
	const float w = p.retryWindow;
	KT1_CHECK(EngineDropped(w, 108, 100, true, 100, 100, 900, 100, p));
	KT1_CHECK(!EngineDropped(w + 1, 108, 100, true, 100, 100, 900, 100, p));
	KT1_CHECK(!EngineDropped(1, 108, 100, false, 100, 100, 900, 100, p));
	KT1_CHECK(!EngineDropped(1, 108.1f, 100, true, 100, 100, 900, 100, p));
	KT1_CHECK(!EngineDropped(1, 100, 100, true, 100, 100, 100 + e, 100, p));
}

KT1_RATE_CASE("ORD-TRK-AIM", "the redirect's tie points, aim and the retries of a dropped redirect") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	float x = 0, z = 0;
	TiePoint(0, 100, 200, 10, p, x, z);
	KT1_CHECK(x == 110.0f && z == 200.0f);
	TiePoint(4, 100, 200, 10, p, x, z);
	KT1_CHECK(std::fabs(x - 100) < 1e-4f && std::fabs(z - 210) < 1e-4f);
	RedirectAim(100, 100, 200, 100, false, p, x, z);
	KT1_CHECK(x == 200.0f + p.arrive && z == 100.0f);
	RedirectAim(100, 100, 200, 100, true, p, x, z);
	KT1_CHECK(x == 200.0f && z == 100.0f);
	RedirectAim(100, 100, 101, 100, false, p, x, z);
	KT1_CHECK(x == 101.0f && z == 100.0f);
	MoveTrack m = RedirectedTrack(8, 500, 100, 509, 100, 40, NO_STEP, 2);
	const Step last = 40 + static_cast<Step>(p.retryWindow);
	KT1_CHECK(RetryDroppedRedirect(m, true, true, last, p));
	KT1_CHECK(!RetryDroppedRedirect(m, true, true, last + 1, p));
	KT1_CHECK(!RetryDroppedRedirect(m, false, true, last, p));
	KT1_CHECK(!RetryDroppedRedirect(m, true, false, last, p));
	m.tries = p.retryMax;
	KT1_CHECK(!RetryDroppedRedirect(m, true, true, last, p));
	m = BeginTrack(7, 500, 100, 40, 0, 0);
	KT1_CHECK(!RetryDroppedRedirect(m, true, true, 41, p));
}

KT1_RATE_CASE("ORD-TRK-AHEAD", "the look ahead and what counts as a friend making progress") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	float x = 0, z = 0;
	KT1_CHECK(!AheadPoint(100, 100, 100.5f, 100, p, x, z));
	KT1_CHECK(AheadPoint(100, 100, 100, 900, p, x, z));
	KT1_CHECK(x == 100.0f && z == 124.0f);
	KT1_CHECK(CountsAsProgressing(p.movingSpeed * 1.5f, nullptr, 500, p));
	KT1_CHECK(!CountsAsProgressing(p.movingSpeed, nullptr, 500, p));
	MoveTrack other = BeginTrack(7, 0, 0, 0, 0, 0);
	KT1_CHECK(!CountsAsProgressing(0, &other, 5, p));
	other.hasAnchor = true;
	other.axAt = 100;
	const Step recent = static_cast<Step>(p.aheadRecent);
	KT1_CHECK(CountsAsProgressing(0, &other, 99 + recent, p));
	KT1_CHECK(!CountsAsProgressing(0, &other, 100 + recent, p));
}

KT1_RATE_CASE("ORD-TRK-FILL-SCHEDULE", "the order's fill, then one a second on the unit's phase, only after no gain") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	const Step second = p.refill;
	KT1_CHECK_EQ(NextRefill(100, 7, second), 100 + second - (107 % second));
	for (UnitId u = 0; u < 40; ++u) {
		const Step next = NextRefill(95, u, second);
		KT1_CHECK(next > 95 && next <= 95 + second && (next + u) % second == 0);
	}
	MoveTrack m = BeginTrack(7, 900, 100, 10, 100, 100);
	NoteGain(m, 800, 10, p);
	KT1_CHECK(FillWanted(m, 10, true, p));
	KT1_CHECK(!FillWanted(m, 9, true, p));
	KT1_CHECK(!FillWanted(m, 10, false, p));
	NoteFill(m, 3, 10, 100, 100, Reach::Reachable, p);
	KT1_CHECK(!IsOrderFill(m) && !m.unreach && !m.skipped);
	KT1_CHECK_EQ(m.nextReach, NextRefill(10, 3, second));
	KT1_CHECK(!FillWanted(m, m.nextReach - 1, true, p));
	m.bestAt = m.nextReach;
	KT1_CHECK(!FillWanted(m, m.nextReach + second - 1, true, p));
	KT1_CHECK(FillWanted(m, m.nextReach + second, true, p));
	m.failOnEnd = true;
	KT1_CHECK(!FillWanted(m, 10000, true, p));
	PostponeRefill(m, 3, 200, p);
	KT1_CHECK_EQ(m.nextReach, NextRefill(200, 3, second));
	NoteFill(m, 3, 20, 100, 100, Reach::Unreachable, p);
	KT1_CHECK(m.unreach);
}

KT1_CASE("ORD-TRK-WIDE-PRUNE", "ground known to be wide open is forgotten when something that blocks appears or goes in it") {
	auto s = NewState();
	const KT1::Core::Move::ReachKey key{1, 2, 2, 8, 8, false};
	constexpr int W = 512;   // squares of 8 elmos
	const std::vector<int32_t> squares{75 * W + 75, 75 * W + 76};   // round (600, 600)
	const auto fill = [&](Step at) { s->wide.Add(key, at, W, squares, s->changes.CellsOf(squares, W, 8, 24)); };
	fill(100);
	s->changes.Mark(600, 600, 8, 99);     // before the fill: it saw this
	s->changes.Mark(3000, 3000, 8, 150);  // elsewhere
	PruneWide(*s, false);
	KT1_CHECK(s->wide.Holds(key, 75, 75, 8));
	s->changes.Mark(600, 600, 8, 100);    // at the fill's step: perhaps after it
	PruneWide(*s, false);
	KT1_CHECK(s->wide.areas.empty());
	fill(200);
	PruneWide(*s, true);                  // the terrain deforms: never kept
	KT1_CHECK(s->wide.areas.empty());
}

KT1_RATE_CASE("ORD-TRK-REFILL-DUE", "a stalled move is filled again only when the answer could change") {
	TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	auto s = NewState();
	MoveTrack m = BeginTrack(7, 3000, 100, 0, 100, 100);
	KT1_CHECK(RefillDue(m, 5, 100, 100, s->changes, false, p));   // never filled
	NoteFill(m, 3, 100, 100, 100, Reach::Reachable, p);
	KT1_CHECK(!RefillDue(m, 130, 100, 100, s->changes, false, p));
	KT1_CHECK(!RefillDue(m, 130, 700, 100, s->changes, false, p));   // moving alone matters only when undecided
	KT1_CHECK(RefillDue(m, 130, 100, 100, s->changes, true, p));
	const Step max = 100 + static_cast<Step>(p.refillMax);
	KT1_CHECK(!RefillDue(m, max - 1, 100, 100, s->changes, false, p));
	KT1_CHECK(RefillDue(m, max, 100, 100, s->changes, false, p));
	s->changes.Mark(3000, 600, 8, 99);   // before the fill
	KT1_CHECK(!RefillDue(m, 130, 100, 100, s->changes, false, p));
	s->changes.Mark(3000, 600, 8, 100);   // near the goal, at the fill's step
	KT1_CHECK(RefillDue(m, 130, 100, 100, s->changes, false, p));
	s->changes.Init(MAP, MAP, 512, 512);
	s->changes.Mark(600, 600, 8, 120);   // near the unit
	KT1_CHECK(RefillDue(m, 130, 100, 100, s->changes, false, p));
	s->changes.Init(MAP, MAP, 512, 512);
	m.lastReach = Reach::Unreachable;
	KT1_CHECK(RefillDue(m, 130, 100, 100, s->changes, false, p));
	m.lastReach = Reach::Undecided;
	KT1_CHECK(!RefillDue(m, 130, 611.9f, 100, s->changes, false, p));
	KT1_CHECK(RefillDue(m, 130, 612, 100, s->changes, false, p));
	p.schedule = false;
	KT1_CHECK(RefillDue(m, 130, 100, 100, s->changes, false, p));
}

KT1_RATE_CASE("ORD-TRK-GOAL-CHANGE", "a blocking change near the goal since the last fill asks for a fill at once (PTH-003 R2)") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	auto s = NewState();
	MoveTrack m = BeginTrack(7, 3000, 100, 0, 100, 100);
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));   // the order's own fill comes first
	NoteFill(m, 3, 100, 100, 100, Reach::Reachable, p);
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));
	s->changes.Mark(3000, 100, 8, 100);   // at the fill's step: the fill saw it
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));
	s->changes.Mark(3000, 100, 8, 101);   // after the fill, at the goal
	KT1_CHECK(GoalChangedSinceFill(m, s->changes, true, p));
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, false, p));   // inside structures: no fill
	m.failOnEnd = true;
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));
	m.failOnEnd = false;
	NoteFill(m, 3, 110, 100, 100, Reach::Reachable, p);
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));   // seen by the new fill
	s->changes.Init(MAP, MAP, 512, 512);
	s->changes.Mark(100, 2500, 8, 120);   // far from the goal (near the unit counts only for a stalled refill)
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));
	s->changes.Mark(3000, 100, 8, 120);
	NoteFill(m, 3, 115, 100, 100, Reach::Unreachable, p);
	KT1_CHECK(!GoalChangedSinceFill(m, s->changes, true, p));   // already unreachable: the stalled rules decide
}

KT1_RATE_CASE("ORD-TRK-BUDGET", "the far goal's skipped fill, its make-up and the pass's budget") {
	TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	KT1_CHECK(!OrderFillBeyond(0, 0, p.beyond, p.beyond, p.beyond));
	KT1_CHECK(OrderFillBeyond(0, 0, 0, -p.beyond - 1, p.beyond));
	MoveTrack m = BeginTrack(7, 3000, 100, 0, 100, 100);
	RecordSkippedFill(m, 3, 10, 100, 100, p);
	KT1_CHECK(m.skipped && !m.unreach && m.lastReach == Reach::Undecided && m.reachAt == 10 && !IsOrderFill(m));
	KT1_CHECK(!MakeUpFillWanted(m, 100, true, p));   // moving
	m.still = 20;
	const Step trust = 20 + static_cast<Step>(p.trustStill);
	KT1_CHECK(!MakeUpFillWanted(m, trust - 1, true, p));
	KT1_CHECK(MakeUpFillWanted(m, trust, true, p));
	KT1_CHECK(!MakeUpFillWanted(m, trust, false, p));
	m.failOnEnd = true;
	KT1_CHECK(!MakeUpFillWanted(m, trust, true, p));
	auto s = NewState();
	s->fillSquaresUsed = p.fillBudget - 1;
	KT1_CHECK(BudgetLeft(*s, p));
	s->fillSquaresUsed = p.fillBudget;
	KT1_CHECK(!BudgetLeft(*s, p));
	p.fillBudget = 0;
	KT1_CHECK(BudgetLeft(*s, p));
}
