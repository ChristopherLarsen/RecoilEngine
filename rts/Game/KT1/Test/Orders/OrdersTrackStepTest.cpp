/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the tracking pass (TrackStep.h) over several steps against a small world, at 30 and at 10 steps per
// second. The expected steps are ord_orders.lua's.

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "../KT1Test.h"
#include "OrdersTrackFake.h"

using namespace KT1::Test::Track;

namespace {
	struct Sim {
		std::unique_ptr<State> s = NewState();
		TrackRun run;
		World w;
		TrackOutput out;
		std::vector<UnitId> movers;
		std::vector<Failure> failed;
		std::vector<TrackOrder> orders;

		explicit Sim(int stepsPerSecond): run(NewRun(stepsPerSecond)) {}

		void Pass(Step now) {
			w.rooms.clear();
			WalkTracking(*s, run.params, run.settings, now, movers, w, out);
			failed.insert(failed.end(), out.failed.begin(), out.failed.end());
			orders.insert(orders.end(), out.orders.begin(), out.orders.end());
		}
		// the passes of the steps from .. to
		void Run(Step from, Step to) {
			for (Step now = from; now <= to; ++now) {
				if (TrackingDue(now, !s->freshUnits.Empty(), run.params))
					Pass(now);
			}
		}
		// a land unit at (100, 100) ordered to (900, 100)
		Unit& Mover(UnitId id, int32_t def = LAND) {
			Unit& u = w.Add(id, def, 100, 100);
			w.Order(id, 900, 100);
			movers.push_back(id);
			return u;
		}
	};

	// a closed area with squares at these points
	std::vector<int32_t> Area(const Sim& sim, const std::vector<std::pair<int, int>>& points) {
		constexpr int WIDE = static_cast<int>(MAP) / 8;
		std::vector<int32_t> squares;
		for (const auto& [x, z]: points)
			squares.push_back(z / 8 * WIDE + x / 8);
		return sim.s->changes.CellsOf(squares, WIDE, 8, 24);
	}

	// the redirects given
	int Inserts(const Sim& sim) {
		return static_cast<int>(std::count_if(sim.orders.begin(), sim.orders.end(),
			[](const TrackOrder& o) { return o.kind == TrackOrderKind::InsertMove; }));
	}

	std::string Fills(const World& w) {
		std::string s;
		for (const std::string& f: w.fills)
			s += (s.empty() ? "" : " ") + f;
		return s;
	}

	std::string Ids(const std::vector<UnitId>& ids) {
		std::string s;
		for (const UnitId id: ids)
			s += (s.empty() ? "" : " ") + std::to_string(id);
		return s;
	}

	// a ship whose goal is closed: the nearest reachable water is 200 elmos short of it
	void ClosedGoal(Sim& sim) {
		sim.Mover(3, SHIP).fill = Fill(Reach::Unreachable, 700, 100);
	}
}

KT1_RATE_CASE("ORD-TRK-STEP-STUCK", "a unit standing alone short of its goal ends as unreachable at the stale step") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3);
	const Step stale = static_cast<Step>(sim.run.params.stuckNoGain);
	sim.Pass(0);
	KT1_CHECK_EQ(sim.out.due.size(), 1u);
	KT1_CHECK_EQ(sim.out.due[0].stale, stale);
	KT1_CHECK_EQ(sim.out.due[0].giveUp, static_cast<Step>(sim.run.params.giveUp));
	sim.Run(1, stale - 1);
	KT1_CHECK(sim.failed.empty());
	sim.Run(stale, stale);
	KT1_CHECK_EQ(sim.failed.size(), 1u);
	KT1_CHECK(sim.failed[0].why == FailReason::Unreachable && sim.failed[0].step == stale);
	KT1_CHECK_EQ(sim.orders.size(), 1u);
	KT1_CHECK(sim.orders[0].kind == TrackOrderKind::Remove && sim.orders[0].tag == 101u);
	KT1_CHECK_EQ(sim.s->failedAt[sim.s->SlotOf(3)], stale);
	KT1_CHECK(TrackOf(*sim.s, 3) == nullptr && sim.s->moveUnits.Empty());
	KT1_CHECK_EQ(sim.s->failures.size(), 1u);
}

KT1_RATE_CASE("ORD-TRK-STEP-QUEUED", "behind a friend: never stuck; no progress at give-up unless the friend moves") {
	Sim sim(testCase.StepsPerSecond());
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	sim.Mover(3).ahead = {{9, 0}};
	sim.Mover(4).ahead = {{9, 5}};
	sim.Run(0, giveUp - 1);
	KT1_CHECK(sim.failed.empty());
	sim.Run(giveUp, giveUp * 2);
	KT1_CHECK_EQ(sim.failed.size(), 1u);
	KT1_CHECK(sim.failed[0].unit == 3 && sim.failed[0].why == FailReason::NoProgress);
	KT1_CHECK_EQ(sim.failed[0].step, giveUp);
	KT1_CHECK(TrackOf(*sim.s, 4) != nullptr);
}

KT1_RATE_CASE("ORD-TRK-STEP-FRIEND-MOVE", "a friend ahead whose own move moved recently holds the give-up off") {
	Sim sim(testCase.StepsPerSecond());
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	const Step recent = static_cast<Step>(sim.run.params.aheadRecent);
	sim.Mover(3).ahead = {{4, 0}};
	Unit& lead = sim.Mover(4);
	lead.facts.speed = 5;
	// the leader drives on, so its anchor keeps moving: the standing follower waits, though the leader reads as still here
	for (Step now = 0; now <= giveUp + 30; ++now) {
		lead.facts.x += 3;
		sim.Run(now, now);
	}
	KT1_CHECK(sim.failed.empty());
	// it stops: its anchor ages past stuck.time, and the follower gives up
	const Step stopped = giveUp + 31;
	Step now = stopped;
	for (; now <= stopped + recent + 3 && sim.failed.empty(); ++now)
		sim.Run(now, now);
	KT1_CHECK(!sim.failed.empty() && sim.failed[0].unit == 3 && sim.failed[0].why == FailReason::NoProgress);
	KT1_CHECK(!sim.failed.empty() && sim.failed[0].step >= stopped + recent - 4);
}

KT1_RATE_CASE("ORD-TRK-STEP-BOXED", "a move of an enclosed unit ends at once, unless it stands in a yard") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3).boxed = true;
	Unit& yard = sim.Mover(4);
	yard.boxed = true;
	yard.inFactory = true;
	sim.Pass(0);
	KT1_CHECK_EQ(sim.failed.size(), 1u);
	KT1_CHECK(sim.failed[0].unit == 3 && sim.failed[0].why == FailReason::BoxedIn);
	KT1_CHECK_EQ(Fills(sim.w), std::string("4:order"));
}

KT1_RATE_CASE("ORD-TRK-STEP-SKIPS", "planes, carried units, other commands and internal moves are passed over") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3, PLANE);
	sim.Mover(4).facts.carried = true;
	sim.Mover(5);
	sim.w.units[5].queue[0].internal = true;
	sim.Mover(6);
	sim.w.units[6].queue[0].kind = CommandKind::Patrol;
	sim.movers.push_back(50);
	sim.Pass(0);
	KT1_CHECK(sim.s->moveUnits.Empty() && sim.orders.empty() && sim.w.fills.empty());
	KT1_CHECK_EQ(Ids(sim.out.missing), std::string("50"));
}

KT1_RATE_CASE("ORD-TRK-STEP-GONE", "a tracked unit the engine deleted: its move ends, a redirected one as a failure") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3);
	ClosedGoal(sim);   // unit 3 again, as a ship: redirected at its first pass
	sim.Mover(4);
	sim.movers = {3, 4};
	sim.Pass(0);
	KT1_CHECK_EQ(sim.out.due.size(), 2u);
	KT1_CHECK(TrackOf(*sim.s, 3)->failOnEnd && !TrackOf(*sim.s, 4)->failOnEnd);
	sim.w.units.erase(3);
	sim.w.units.erase(4);
	sim.Pass(sim.run.params.period);
	KT1_CHECK(sim.out.due.empty() && sim.s->moveUnits.Empty());
	KT1_CHECK(sim.out.failed.size() == 1 && sim.out.failed[0].unit == 3);
}

KT1_RATE_CASE("ORD-TRK-STEP-ORDER", "the movers in their order, then the other tracked units ascending") {
	Sim sim(testCase.StepsPerSecond());
	for (const UnitId id: {9, 3, 7, 5})
		sim.Mover(id);
	sim.Pass(0);
	KT1_CHECK_EQ(Ids(sim.out.visited), std::string("9 3 7 5"));
	sim.movers = {7, 2};
	sim.w.Add(2, LAND, 0, 0);
	sim.Pass(3);
	KT1_CHECK_EQ(Ids(sim.out.visited), std::string("7 2 3 5 9"));
}

KT1_RATE_CASE("ORD-TRK-STEP-BUDGET", "16,384 squares a pass; a dearer fill is paid off first, the rest wait in the movers' order") {
	Sim sim(testCase.StepsPerSecond());
	for (const UnitId id: {8, 3, 5, 4, 9, 6})
		sim.Mover(id).fill = Fill(Reach::Undecided, 0, 0, SQUARES, false);
	sim.Pass(0);
	KT1_CHECK_EQ(Fills(sim.w), std::string("8:order"));
	KT1_CHECK_EQ(sim.out.fillSquares, 65536);
	const Step period = sim.run.params.period;
	for (int pass = 1; pass <= 3; ++pass) {
		sim.Pass(period * pass);
		KT1_CHECK_EQ(Fills(sim.w), std::string("8:order"));
		KT1_CHECK_EQ(sim.out.fillSquares, 0);
	}
	sim.Pass(period * 4);
	KT1_CHECK_EQ(Fills(sim.w), std::string("8:order 3:order"));
	// answers from an area already filled cost little: all in one pass
	Sim shared(testCase.StepsPerSecond());
	for (const UnitId id: {8, 3, 5, 4, 9, 6}) {
		shared.Mover(id).fill = Fill(Reach::Undecided, 0, 0, SQUARES, false);
		shared.w.units[id].fill.cost = 1000;
	}
	shared.Pass(0);
	KT1_CHECK_EQ(shared.w.fills.size(), 6u);
	KT1_CHECK_EQ(shared.out.fillSquares, 6000);
}

KT1_RATE_CASE("ORD-TRK-STEP-KNOWN", "a closed area larger than the budget: one fill answers every unit in it in the same pass, and none is given up") {
	for (const float squares: {8000.0f, 17000.0f, 40000.0f, 60000.0f}) {
		Sim sim(testCase.StepsPerSecond());
		for (UnitId id = 1; id <= 40; ++id) {
			Unit& u = sim.Mover(id);
			u.room = 1;
			u.fill = Fill(Reach::Unreachable, 700, 100, squares);
			u.fill.area = Area(sim, {{100, 100}, {700, 100}});
		}
		sim.Pass(0);
		KT1_CHECK_EQ(sim.w.fills.front(), std::string("1:order"));
		KT1_CHECK_EQ(sim.w.fills[1], std::string("2:known"));
		if (squares <= 40000)                       // 60,000: the known answers' own limit takes 35 of them
			KT1_CHECK_EQ(sim.w.fills.size(), 40u);
		KT1_CHECK_EQ(sim.out.fillSquares, static_cast<int32_t>(squares));
		sim.Run(1, testCase.StepsPerSecond() * 3);
		KT1_CHECK_EQ(Inserts(sim), 40);
		KT1_CHECK(sim.failed.empty());
	}
}

KT1_RATE_CASE("ORD-TRK-STEP-WAITS", "separate large areas: a move is not given up while its fill waits for the budget") {
	Sim sim(testCase.StepsPerSecond());
	for (UnitId id = 1; id <= 40; ++id)
		sim.Mover(id).fill = Fill(Reach::Unreachable, 850, 100, SQUARES);   // near the goal: used at once
	sim.Run(0, testCase.StepsPerSecond() * 17);                                 // four passes each: the last at 15.6 s
	KT1_CHECK_EQ(Inserts(sim), 40);
}

KT1_RATE_CASE("ORD-TRK-STEP-DEBT", "ten moves dropped at once leave a debt of one whole fill: a new order is filled four passes later") {
	Sim sim(testCase.StepsPerSecond());
	for (UnitId id = 1; id <= 10; ++id)
		sim.Mover(id).fill = Fill(Reach::Reachable, 0, 0, 100);
	sim.Pass(0);
	for (UnitId id = 1; id <= 10; ++id) {
		sim.w.units[id].queue.clear();
		sim.w.units[id].fill = Fill(Reach::Undecided, 400, 100, SQUARES);
	}
	const Step period = sim.run.params.period;
	sim.Pass(period);
	KT1_CHECK(sim.out.fillSquares >= 655360);
	sim.w.fills.clear();
	sim.Mover(20);
	for (int pass = 2; pass <= 4; ++pass)
		sim.Pass(period * pass);
	KT1_CHECK_EQ(Fills(sim.w), std::string());
	sim.Pass(period * 5);
	KT1_CHECK_EQ(Fills(sim.w), std::string("20:order"));
}

// PROBE-MOVE3-GOROUND-NEXT-ORDER (L23304): the move into the box was dropped and never driven
KT1_RATE_CASE("ORD-TRK-STEP-NEXT", "a move to a closed goal that the engine drops at once is redirected with an order behind it too, a player's new order is not") {
	for (const bool replaced: {false, true}) {
		for (const CommandKind next: {CommandKind::Move, CommandKind::Attack}) {
			Sim sim(testCase.StepsPerSecond());
			Unit& u = sim.Mover(1);
			u.fill = Fill(Reach::Undecided, 400, 100);
			const uint32_t behind = ++sim.w.nextTag;
			u.queue.push_back({next, behind, 100, 900, false});
			sim.Pass(0);
			KT1_CHECK_EQ(Inserts(sim), 0);
			u.fill = Fill(Reach::Unreachable, 400, 100);
			if (replaced)
				u.queue = {{next, ++sim.w.nextTag, 100, 900, false}};
			else
				u.queue.erase(u.queue.begin());                           // the engine's drop
			sim.Pass(sim.run.params.period);
			KT1_CHECK_EQ(Inserts(sim), replaced ? 0 : 1);
			KT1_CHECK_EQ(static_cast<int>(u.queue.size()), replaced ? 1 : 2);
			if (!replaced)
				KT1_CHECK(u.queue.back().tag == behind);                  // carried out after it
			sim.Pass(sim.run.params.period * 2);
			KT1_CHECK_EQ(Inserts(sim), replaced ? 0 : 1);
			KT1_CHECK(sim.failed.empty());
		}
	}
	Sim sim(testCase.StepsPerSecond());                              // the redirect refused: the next order is not taken for it
	Unit& u = sim.Mover(1);
	u.fill = Fill(Reach::Undecided, 400, 100);
	u.queue.push_back({CommandKind::Move, ++sim.w.nextTag, 100, 900, false});
	sim.Pass(0);
	u.queue.erase(u.queue.begin());
	u.fill = Fill(Reach::Unreachable, 400, 100);
	sim.w.dropInserts = true;
	sim.Pass(sim.run.params.period);
	KT1_CHECK_EQ(static_cast<int>(u.queue.size()), 1);
	KT1_CHECK_EQ(static_cast<int>(sim.failed.size()), 1);
}

KT1_RATE_CASE("ORD-TRK-STEP-LONGEST", "a first fill is run in its turn, though units of lower id ask for dear repeats without end") {
	Sim sim(testCase.StepsPerSecond());
	for (const UnitId id: {1, 2, 3, 4}) {
		Unit& u = sim.Mover(id, SHIP);                          // its answer is refused as stale and asked for again each second
		u.fill = Fill(Reach::Unreachable, 105, 100, SQUARES);
		u.ahead = {{60, 5}};
	}
	const Step second = testCase.StepsPerSecond();
	sim.Run(0, second * 3);
	sim.Mover(50);
	sim.Run(second * 3 + 1, second * 5 + second / 2);               // four such fills take 1.6 s, and more is asked than there is budget for
	KT1_CHECK_EQ(std::count(sim.w.fills.begin(), sim.w.fills.end(), std::string("50:order")), std::ptrdiff_t(1));
	KT1_CHECK(sim.failed.empty());
}

KT1_RATE_CASE("ORD-TRK-STEP-AREA-YARD", "a factory's yard at the edge of a closed area: one refill when it opens and one when it closes") {
	Sim sim(testCase.StepsPerSecond());
	const Step second = testCase.StepsPerSecond();
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 700, 100);
	u.fill.area = Area(sim, {{100, 100}, {700, 100}, {2500, 2500}});
	u.ahead = {{9, 5}};
	sim.Run(0, second * 2);
	const float side = BlockRadius(sim.s->defs[PLANT]);
	sim.s->changes.Mark(2600, 2500, side, second * 2);              // the squares beyond it stay closed: the same answer
	sim.Run(second * 2 + 1, second * 5);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill"));
	sim.s->changes.Mark(2600, 2500, side, second * 5);
	sim.Run(second * 5 + 1, second * 8);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill 3:refill"));
}

KT1_RATE_CASE("ORD-TRK-STEP-TURNS", "refills that wait for the budget go in turn, after every order's own fill") {
	Sim sim(testCase.StepsPerSecond());
	sim.run.settings.terrainDeforms = true;         // each of them due every second
	const std::vector<UnitId> ids = {3, 4, 5, 6, 7, 8};
	for (const UnitId id: ids) {
		Unit& u = sim.Mover(id);
		u.fill = Fill(Reach::Undecided, 0, 0, SQUARES, false);
		u.ahead = {{99, 5}};                        // jammed behind a friend that moves: it keeps its order
	}
	const Step second = testCase.StepsPerSecond();
	// a fill takes four passes. Unit 3's refill waits behind the orders, but no longer than to the tenth-pass slot at 2 s
	sim.Run(0, sim.run.params.period * 24);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 4:order 5:order 6:order 7:order 3:refill 8:order"));
	sim.w.fills.clear();
	sim.Run(sim.run.params.period * 24 + 1, second * 12);           // one fill in four passes, ten passes a second: 25 or so
	int least = 1000, most = 0;
	for (const UnitId id: ids) {
		const int n = static_cast<int>(std::count(sim.w.fills.begin(), sim.w.fills.end(), std::to_string(id) + ":refill"));
		least = std::min(least, n);
		most = std::max(most, n);
	}
	KT1_CHECK(least >= 3 && most <= least + 2);
	KT1_CHECK(sim.failed.empty());
}

KT1_RATE_CASE("ORD-TRK-STEP-FAR", "a far goal gets no order fill until the unit has stood a second") {
	Sim sim(testCase.StepsPerSecond());
	Unit& u = sim.Mover(3);
	sim.w.Order(3, 3000, 100);
	sim.w.Add(4, SHIP, 100, 100);
	sim.w.Order(4, 3000, 100);
	sim.movers.push_back(4);
	u.facts.speed = 5;
	sim.Pass(0);
	KT1_CHECK_EQ(Fills(sim.w), std::string("4:order"));   // ships keep the order fill
	KT1_CHECK(TrackOf(*sim.s, 3)->skipped);
	KT1_CHECK_EQ(sim.out.due[0].stale, NO_STEP);
	const Step trust = static_cast<Step>(sim.run.params.trustStill);
	u.facts.speed = 0;
	sim.w.fills.clear();
	const Step stands = sim.run.params.period;
	sim.Run(stands, stands + trust - 1);
	KT1_CHECK(TrackOf(*sim.s, 3)->skipped);
	sim.Run(stands + trust, stands + trust);
	// the recorded fill had run before, so the made-up one is a refill
	KT1_CHECK(!TrackOf(*sim.s, 3)->skipped);
	bool filled = false;
	for (const std::string& f: sim.w.fills)
		filled = filled || f == "3:refill";
	KT1_CHECK(filled);
}

KT1_RATE_CASE("ORD-TRK-STEP-REDIRECT", "a closed goal: redirected to the nearest point, then ended there") {
	Sim sim(testCase.StepsPerSecond());
	ClosedGoal(sim);
	sim.Pass(0);
	KT1_CHECK_EQ(sim.orders.size(), 2u);
	KT1_CHECK(sim.orders[0].kind == TrackOrderKind::InsertMove && sim.orders[1].kind == TrackOrderKind::Remove);
	KT1_CHECK_EQ(sim.orders[1].tag, 101u);
	KT1_CHECK(sim.w.probes > 0);
	KT1_CHECK_EQ(sim.out.stops.size(), 1u);
	// the point nearest the unit among those as near the goal: straight on the near side
	KT1_CHECK(std::fabs(sim.out.stops[0].x - 700) < 0.01f && std::fabs(sim.out.stops[0].z - 100) < 0.01f);
	const float aim = sim.out.stops[0].x + sim.run.params.arrive;
	KT1_CHECK(std::fabs(sim.orders[0].x - aim) < 0.01f);
	KT1_CHECK_EQ(sim.orders[0].y, (sim.orders[0].x + sim.orders[0].z) / 100);
	const MoveTrack* m = TrackOf(*sim.s, 3);
	KT1_CHECK(m != nullptr && m->failOnEnd && m->tag == 102u && m->start == 0 && m->gx == sim.out.stops[0].x);
	KT1_CHECK(sim.s->stop[sim.s->SlotOf(3)].set);
	// it arrives and stands
	sim.w.units[3].facts.x = 700;
	const Step period = sim.run.params.period;
	const Step stop = static_cast<Step>(sim.run.params.stopStill);
	sim.Run(period, period + stop - 1);
	KT1_CHECK(sim.failed.empty());
	sim.Run(period + stop, period + stop);
	KT1_CHECK(sim.failed.size() == 1 && sim.failed[0].why == FailReason::Unreachable);
	KT1_CHECK_EQ(sim.orders.size(), 3u);
}

KT1_RATE_CASE("ORD-TRK-REDIRECT-CENTRE", "03-091 an exact completed fill keeps the ranked legal centre instead of probing a circle") {
	Sim sim(testCase.StepsPerSecond());
	Unit& ship = sim.Mover(3, SHIP);
	ship.route.exactGoal = true;
	ship.fill = Fill(Reach::Unreachable, 704, 112);
	sim.Pass(0);
	KT1_CHECK(sim.w.probes == 0 && sim.out.stops.size() == 1);
	KT1_CHECK(ship.queue.size() == 1 && ship.queue.front().x == 704 && ship.queue.front().z == 112);
	const MoveTrack* track = TrackOf(*sim.s, 3);
	KT1_CHECK(track && track->failOnEnd && track->gx == 704 && track->gz == 112);
}

KT1_RATE_CASE("ORD-TRK-REDIRECT-EDGE", "03-091 the arrival allowance cannot move the redirect off the map") {
	Sim sim(testCase.StepsPerSecond());
	sim.run.settings.mapZ = MAP / 2;
	Unit& west = sim.Mover(3, SHIP);
	west.queue.front().x = 2;
	west.fill = Fill(Reach::Unreachable, 8, 100);
	Unit& south = sim.Mover(4, SHIP);
	south.queue.front().x = 100;
	south.queue.front().z = MAP / 2 - 2;
	south.fill = Fill(Reach::Unreachable, 100, MAP / 2 - 8);
	sim.Pass(0);
	KT1_CHECK(sim.out.stops.size() == 2 && sim.failed.empty());
	KT1_CHECK(west.queue.size() == 1 && west.queue.front().x >= 0 && west.queue.front().x < 0.01f);
	KT1_CHECK(south.queue.size() == 1 && south.queue.front().z <= MAP / 2 - 1 && south.queue.front().z > MAP / 2 - 1.01f);
	KT1_CHECK(sim.out.stops.size() == 2 && std::fabs(sim.out.stops[0].x - 8) < 0.01f);
	KT1_CHECK(sim.out.stops.size() == 2 && std::fabs(sim.out.stops[1].z - (MAP / 2 - 8)) < 0.01f);
}

KT1_RATE_CASE("ORD-TRK-REDIRECT-REFUSED", "03-091 a refused redirect cannot adopt or delete the next queued waypoint") {
	Sim sim(testCase.StepsPerSecond());
	ClosedGoal(sim);
	Unit& u = sim.w.units[3];
	u.queue.push_back({CommandKind::Move, 200, 300, 400, false});
	sim.w.dropInserts = true;
	sim.Pass(0);
	KT1_CHECK(sim.failed.size() == 1 && sim.failed[0].why == FailReason::Unreachable);
	KT1_CHECK(sim.out.stops.empty() && TrackOf(*sim.s, 3) == nullptr);
	KT1_CHECK(u.queue.size() == 1 && u.queue.front().tag == 200u);
	u.fill = Fill(Reach::Reachable);
	sim.Pass(sim.run.params.period);
	const MoveTrack* next = TrackOf(*sim.s, 3);
	KT1_CHECK(next != nullptr && next->tag == 200u && !next->failOnEnd);
	KT1_CHECK(next != nullptr && next->gx == 300 && next->gz == 400);
}

KT1_RATE_CASE("ORD-TRK-STEP-HELD", "no redirect in a stale fill; a far land verdict waits for the unit to stop") {
	Sim sim(testCase.StepsPerSecond());
	Unit& stale = sim.Mover(3, SHIP);
	stale.fill = Fill(Reach::Unreachable, 105, 100);
	Unit& detour = sim.Mover(4);
	detour.fill = Fill(Reach::Unreachable, 400, 100, SQUARES);
	detour.facts.speed = 5;
	sim.Pass(0);
	KT1_CHECK(sim.orders.empty());
	KT1_CHECK(TrackOf(*sim.s, 3)->unreach && TrackOf(*sim.s, 4)->unreach);
	// the detour stops: its far verdict is acted on at a later refill
	detour.facts.speed = 0;
	sim.Run(1, sim.run.params.refill * 3);
	KT1_CHECK(sim.s->stop[sim.s->SlotOf(4)].set);
	KT1_CHECK(!sim.s->stop[sim.s->SlotOf(3)].set);
}

KT1_RATE_CASE("ORD-TRK-STEP-CROWD", "an unreachable goal is not filled again each second while the answer cannot be used") {
	Sim sim(testCase.StepsPerSecond());
	const Step refill = sim.run.params.refill;
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 700, 100);   // 200 elmos short of the goal: a far verdict
	u.fill.area = Area(sim, {{100, 100}, {700, 100}});
	u.ahead = {{9, 5}};                            // in the crowd: a friend ahead that still moves
	sim.Run(0, refill * 8);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order"));
	// the friend goes before the stuck limit: the next refill is run, and used at once
	Sim gone(testCase.StepsPerSecond());
	Unit& g = gone.Mover(3);
	g.fill = Fill(Reach::Unreachable, 700, 100);
	g.fill.area = Area(gone, {{100, 100}, {700, 100}});
	g.ahead = {{9, 5}};
	const Step period = gone.run.params.period;
	gone.Run(0, refill + period);
	g.ahead.clear();
	gone.Run(refill + period + 1, refill * 2 + period);
	KT1_CHECK_EQ(Fills(gone.w), std::string("3:order 3:refill"));
	KT1_CHECK(TrackOf(*gone.s, 3) != nullptr && TrackOf(*gone.s, 3)->failOnEnd);
	// a change near the goal is still looked at in the crowd
	Sim change(testCase.StepsPerSecond());
	Unit& v = change.Mover(3);
	v.fill = Fill(Reach::Unreachable, 700, 100);
	v.fill.area = Area(change, {{100, 100}, {700, 100}});
	v.ahead = {{9, 5}};
	change.Run(0, refill * 3);
	change.s->changes.Mark(900, 100, 8, refill * 3);
	change.Run(refill * 3 + 1, refill * 5);
	KT1_CHECK_EQ(Fills(change.w), std::string("3:order 3:refill"));
}

KT1_RATE_CASE("ORD-TRK-STEP-AREA-CHANGE", "a wall that opens far from the unit and the goal, at the edge of its closed area: filled again within a second") {
	Sim sim(testCase.StepsPerSecond());
	const Step second = testCase.StepsPerSecond();
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 700, 100);
	u.fill.area = Area(sim, {{100, 100}, {700, 100}, {2500, 2500}});
	u.ahead = {{9, 5}};
	sim.Run(0, second * 2);
	sim.s->changes.Mark(3500, 600, 8, second * 2);      // a wreck elsewhere on the map: not its area
	sim.Run(second * 2 + 1, second * 4);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order"));
	sim.s->changes.Mark(2500, 2500, 8, second * 4);     // the wall: the new nearest point is close to the goal
	u.fill.nx = 850;
	sim.Run(second * 4 + 1, second * 5 + sim.run.params.period);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill"));
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && TrackOf(*sim.s, 3)->failOnEnd);   // redirected without standing still
}

KT1_RATE_CASE("ORD-TRK-STEP-AREA-DEATH", "a dead structure frees its ground after its death script: the mark made then asks for one more fill") {
	Sim sim(testCase.StepsPerSecond());
	const Step second = testCase.StepsPerSecond();
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 700, 100);
	u.fill.area = Area(sim, {{100, 100}, {700, 100}, {2500, 2500}});
	u.ahead = {{9, 5}};
	sim.Run(0, second * 2);
	sim.s->changes.Mark(2500, 2500, 16, second * 2);    // killed: its ground is still blocked, so the refill repeats the answer
	sim.Run(second * 2 + 1, second * 4);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill"));
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && TrackOf(*sim.s, 3)->unreach);
	sim.s->changes.Mark(2500, 2500, 16, second * 4);    // deleted
	u.fill = Fill(Reach::Reachable, 900, 100);
	sim.Run(second * 4 + 1, second * 5 + sim.run.params.period);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill 3:refill"));
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && !TrackOf(*sim.s, 3)->unreach);
}

KT1_RATE_CASE("ORD-TRK-STEP-AREA-TURN", "a footprint that turns is filled again; one whose sides are equal has one shape and is not") {
	Sim sim(testCase.StepsPerSecond());
	const Step second = testCase.StepsPerSecond();
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 700, 100);
	u.fill.area = Area(sim, {{100, 100}, {700, 100}});
	u.fill.shape = u.shape = 1;
	u.ahead = {{9, 5}};
	sim.Run(0, second * 3);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order"));
	u.fill.shape = u.shape = 2;
	sim.Run(second * 3 + 1, second * 6);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:order 3:refill"));
}

KT1_RATE_CASE("ORD-TRK-STEP-AREA-POCKET", "in a tiny pocket each second is looked at: a unit that becomes boxed in is redirected without standing still") {
	Sim sim(testCase.StepsPerSecond());
	const Step second = testCase.StepsPerSecond();
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 300, 100, 9);
	u.fill.area = Area(sim, {{100, 100}});
	u.ahead = {{9, 5}};
	sim.Run(0, second * 3);
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && !TrackOf(*sim.s, 3)->failOnEnd);
	u.boxed = true;
	sim.Run(second * 3 + 1, second * 4 + sim.run.params.period);
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && TrackOf(*sim.s, 3)->failOnEnd);
}

KT1_RATE_CASE("ORD-TRK-AREA-HOLDS", "when an unreachable answer still stands, and which cells an area takes") {
	const TrackParams p = NewRun(testCase.StepsPerSecond()).params;
	auto s = NewState();
	// 512-elmo cells: a square a margin away from the cell's side takes one cell, one at the side takes both
	KT1_CHECK_EQ(s->changes.CellsOf({20 * 512 + 20}, 512, 8, 24).size(), 1u);
	KT1_CHECK_EQ(s->changes.CellsOf({20 * 512 + 62}, 512, 8, 24).size(), 2u);
	const std::vector<int32_t> cells = s->changes.CellsOf({20 * 512 + 20, 20 * 512 + 200}, 512, 8, 24);
	MoveTrack m = BeginTrack(7, 900, 100, 0, 100, 100);
	NoteFill(m, 3, 100, 100, 100, Reach::Unreachable, p);
	KT1_CHECK(!ClosedAreaHolds(*s, m, 100, 100, 0));             // nothing known of the area
	m.area = KeepArea(*s, cells);
	KT1_CHECK(m.area != 0 && KeepArea(*s, cells) == m.area && s->areas.size() == 1u);
	KT1_CHECK(ClosedAreaHolds(*s, m, 100, 100, 0));
	KT1_CHECK(!ClosedAreaHolds(*s, m, 100, 100, 1));
	KT1_CHECK(!ClosedAreaHolds(*s, m, 100, 3000, 0));            // carried elsewhere
	m.offGrid = true;
	KT1_CHECK(ClosedAreaHolds(*s, m, 105, 100, 0) && !ClosedAreaHolds(*s, m, 108, 100, 0));
	m.offGrid = false;
	s->changes.Mark(1700, 100, 8, 99);                           // before the fill
	KT1_CHECK(ClosedAreaHolds(*s, m, 100, 100, 0));
	s->changes.Mark(1700, 100, 8, 100);
	KT1_CHECK(!ClosedAreaHolds(*s, m, 100, 100, 0));
	DropUnusedAreas(*s);                                         // no move rests on it
	KT1_CHECK(s->areas.empty());
}

KT1_RATE_CASE("ORD-TRK-STEP-DROPPED", "a land move the engine drops at once is redirected from the drop fill") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3);
	sim.Pass(0);
	sim.w.units[3].queue.clear();
	sim.w.units[3].fill = Fill(Reach::Undecided, 400, 100, SQUARES);
	sim.w.fills.clear();
	sim.Pass(sim.run.params.period);
	KT1_CHECK_EQ(Fills(sim.w), std::string("3:drop"));
	KT1_CHECK_EQ(sim.orders.size(), 2u);
	KT1_CHECK(TrackOf(*sim.s, 3) != nullptr && TrackOf(*sim.s, 3)->failOnEnd);
	KT1_CHECK_EQ(sim.out.fillSquares, 65536 * (1 + sim.w.probes));   // the tie points are fills too
	// later than the window it is an ordinary end: nothing is asked
	Sim late(testCase.StepsPerSecond());
	late.Mover(3);
	late.Pass(0);
	late.w.units[3].queue.clear();
	late.w.fills.clear();
	late.Pass(static_cast<Step>(late.run.params.retryWindow) + 1);
	KT1_CHECK(late.w.fills.empty() && late.orders.empty() && late.failed.empty() && late.s->moveUnits.Empty());
}

// kt1steplight 512: fewer fills, and nothing else of the match changes, the budget of the later passes neither
KT1_RATE_CASE("ORD-TRK-STEP-TIES", "the tie points asked nearest first: the same orders and stop, and from the next pass on the same state") {
	const auto run = [&](bool nearest, Reach verdict) {
		auto sim = std::make_unique<Sim>(testCase.StepsPerSecond());
		sim->run.params.tiesNearest = nearest;
		sim->Mover(3);
		sim->Pass(0);
		sim->w.units[3].queue.clear();
		sim->w.units[3].fill = Fill(verdict, 900, 700, SQUARES);   // beside the goal: tie points lie nearer the unit
		sim->Pass(sim->run.params.period);
		return sim;
	};
	for (const Reach verdict: {Reach::Undecided, Reach::Unreachable}) {
		const auto turns = run(false, verdict), nearest = run(true, verdict);
		KT1_CHECK(turns->w.probes > 1 && nearest->w.probes > 0);
		KT1_CHECK((nearest->w.probes < turns->w.probes) == (verdict == Reach::Undecided));   // after another verdict the budget would tell
		KT1_CHECK(turns->orders.size() == nearest->orders.size() && turns->orders.size() == 2u);
		KT1_CHECK(turns->orders[0].x == nearest->orders[0].x && turns->orders[0].z == nearest->orders[0].z);
		for (int pass = 2; pass < 9; ++pass) {
			turns->Pass(pass * turns->run.params.period);
			nearest->Pass(pass * nearest->run.params.period);
			KT1_CHECK_EQ(turns->s->fillSquaresUsed, nearest->s->fillSquaresUsed);
			KT1_CHECK_EQ(turns->s->fillTurn, nearest->s->fillTurn);
		}
	}
}

// PROBE-MOVE3-GOROUND-STOP: the stopped tank drove off again
KT1_RATE_CASE("ORD-TRK-STEP-STOPPED", "a move to a closed goal that the player stops is not given again, redirected already or not") {
	for (const bool redirected: {false, true}) {
		Sim sim(testCase.StepsPerSecond());
		if (redirected)
			ClosedGoal(sim);
		else
			sim.Mover(3);
		sim.Pass(0);
		KT1_CHECK_EQ(TrackOf(*sim.s, 3)->failOnEnd, redirected);
		sim.w.units[3].queue.clear();
		sim.w.units[3].fill = Fill(Reach::Unreachable, 400, 100, SQUARES);
		ApplyTrackEvent(*sim.s, {TrackEventKind::Stopped, 3});
		sim.Pass(sim.run.params.period);
		KT1_CHECK(sim.w.units[3].queue.empty() && sim.failed.empty() && TrackOf(*sim.s, 3) == nullptr);
	}
}

// PROBE-MOVE3-GOROUND-REMOVED: the engine had dropped the order already when the player's removal came, and the tank drove off after all
KT1_RATE_CASE("ORD-TRK-STEP-REMOVED", "a removal names the tracked move by its tag or by its kind, in the queue still or dropped already") {
	constexpr int32_t MOVE = 10, FIGHT = 16;   // CMD_MOVE, CMD_FIGHT
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3);
	const auto names = [&sim](float value, bool byKind) {
		const float other = 9999;
		return RemovesTracked(*sim.s, 3, std::vector<float>{other, value}, byKind, MOVE);
	};
	KT1_CHECK(!names(MOVE, true));                         // nothing tracked yet
	sim.Pass(0);
	const float tag = static_cast<float>(TrackOf(*sim.s, 3)->tag);
	KT1_CHECK(names(tag, false) && names(MOVE, true));
	KT1_CHECK(!names(tag + 1, false) && !names(FIGHT, true));
	KT1_CHECK(!RemovesTracked(*sim.s, 3, {}, false, MOVE) && !RemovesTracked(*sim.s, 4, std::vector<float>{tag}, false, MOVE));
	sim.w.units[3].queue.clear();                          // dropped by the engine, no pass yet
	sim.w.units[3].fill = Fill(Reach::Unreachable, 400, 100, SQUARES);
	KT1_CHECK(names(tag, false));
	ApplyTrackEvent(*sim.s, {TrackEventKind::Stopped, 3});
	sim.Pass(sim.run.params.period);
	KT1_CHECK(sim.w.units[3].queue.empty() && sim.failed.empty() && TrackOf(*sim.s, 3) == nullptr);
}

KT1_RATE_CASE("ORD-TRK-STEP-RETRY", "a redirect gone at once is given again three times, then failed") {
	Sim sim(testCase.StepsPerSecond());
	ClosedGoal(sim);
	sim.Pass(0);
	for (Step now = 1; now <= 3; ++now) {
		sim.w.units[3].queue.clear();
		sim.Pass(now);
		const MoveTrack* m = TrackOf(*sim.s, 3);
		KT1_CHECK(m != nullptr && m->tries == now && m->start == 0 && sim.out.orders.size() == 1);
	}
	sim.w.units[3].queue.clear();
	sim.Pass(4);
	KT1_CHECK(sim.out.orders.empty() && sim.failed.size() == 1 && TrackOf(*sim.s, 3) == nullptr);
}

KT1_RATE_CASE("ORD-TRK-STEP-UNREACH-END", "the engine ending a move short of an unreachable goal is published") {
	Sim sim(testCase.StepsPerSecond());
	Unit& u = sim.Mover(3);
	u.fill = Fill(Reach::Unreachable, 400, 100, SQUARES);
	u.facts.speed = 5;
	sim.Pass(0);
	u.facts.x = 400;
	u.queue = {{CommandKind::Attack, 200, 0, 0, false}};
	sim.Pass(30);
	KT1_CHECK(sim.failed.size() == 1 && sim.orders.empty() && sim.s->moveUnits.Empty());
}

KT1_RATE_CASE("ORD-TRK-STEP-FOLLOWER", "with the engine's route follower no move is ended for standing") {
	Sim sim(testCase.StepsPerSecond());
	sim.run.settings.routeFollow = true;   // the mod option supcomroutefollow "1" (off by default since a739c420b3)
	sim.Mover(3, FOLLOWER).route.routeWaits = true;
	sim.Mover(4);
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	sim.Run(0, giveUp * 2);
	KT1_CHECK(sim.failed.size() == 1 && sim.failed[0].unit == 4);
	KT1_CHECK_EQ(static_cast<int>(sim.s->routeEngine), 1);
	KT1_CHECK(sim.out.due.size() == 1 && sim.out.due[0].stale == NO_STEP && sim.out.due[0].giveUp == NO_STEP);
	// switched off, the old rules hold
	Sim off(testCase.StepsPerSecond());
	off.run.settings.routeFollow = false;
	off.Mover(3, FOLLOWER).route.routeWaits = true;
	off.Run(0, giveUp);
	KT1_CHECK_EQ(off.failed.size(), 1u);
}

KT1_RATE_CASE("ORD-TRK-STEP-STUN", "a stunned unit's clocks wait") {
	Sim sim(testCase.StepsPerSecond());
	Unit& u = sim.Mover(3);
	u.facts.stunned = true;
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	sim.Run(0, giveUp * 3);
	KT1_CHECK(sim.failed.empty());
}

KT1_RATE_CASE("ORD-TRK-STEP-TURN", "a unit turning before it drives off is not stuck, for one whole turn after the order") {
	Sim sim(testCase.StepsPerSecond());
	Unit& u = sim.Mover(3, FOLLOWER);   // the fork's move type: the only one that reports a turn (RouteFacts)
	u.route.turning = true;
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	u.route.fullTurn = static_cast<float>(giveUp * 2);
	sim.Run(0, giveUp * 2);
	KT1_CHECK(sim.failed.empty());
	sim.Run(giveUp * 2 + 1, giveUp * 4);                          // it still turns in one place: the clocks run
	KT1_CHECK_EQ(sim.failed.size(), 1u);
	// the same unit standing without a turn is stuck at the stale step
	Sim stands(testCase.StepsPerSecond());
	stands.Mover(3, FOLLOWER).route.fullTurn = static_cast<float>(giveUp * 2);
	stands.Run(0, giveUp * 2);
	KT1_CHECK_EQ(stands.failed.size(), 1u);
	KT1_CHECK(!stands.failed.empty() && stands.failed[0].step == static_cast<Step>(stands.run.params.stuckNoGain));
}

KT1_RATE_CASE("ORD-TRK-STEP-NUDGED", "PTH-002-G: a unit its neighbours push about is not standing; it gives up only by its place") {
	Sim sim(testCase.StepsPerSecond());
	sim.Mover(3, FOLLOWER).route.moved = true;
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	sim.Run(0, giveUp - 1);
	KT1_CHECK(sim.failed.empty());
	sim.Run(giveUp, giveUp * 2);
	KT1_CHECK_EQ(sim.failed.size(), 1u);
}

KT1_RATE_CASE("ORD-TRK-STEP-REST-CLOCK", "pr-move-107: an order ends after over 30 ticks at rest, not after 5 s in one place while the unit still gets on by small steps") {
	const int sps = testCase.StepsPerSecond();
	const auto ends = [&](bool on, bool nudged, float x) {   // the step its order ends, NO_STEP: not in half a minute
		Sim sim(sps);
		Unit& u = sim.Mover(3, FOLLOWER);
		u.route.restClock = on;
		u.route.moved = nudged;
		u.facts.x = x;
		sim.Run(0, 30 * sps);
		return sim.failed.empty() ? NO_STEP : sim.failed[0].step;
	};
	Sim sim(sps);
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp), period = sim.run.params.period;
	constexpr float FAR_OFF = 100, IN_CROWD = 810;                      // Mover's goal is at 900
	KT1_CHECK_EQ(ends(false, true, FAR_OFF), giveUp);                 // the fault: L23299, 8 of 9 orders ended so at the gap
	KT1_CHECK_EQ(ends(true, true, FAR_OFF), NO_STEP);
	KT1_CHECK_EQ(ends(true, true, IN_CROWD), giveUp);         // in the crowd at its goal: as before (PTH-002-J)
	KT1_CHECK(ends(false, false, FAR_OFF) < 3 * sps);
	const Step rest = ends(true, false, FAR_OFF);                     // dead still: after 3 s, not before
	KT1_CHECK(rest > 3 * sps && rest <= 3 * sps + 2 * period);
	// let go after a long shove it ends once it has stood for the 30 ticks, and behind others that stand too
	Unit& u = sim.Mover(3, FOLLOWER);
	u.route.restClock = true;
	u.route.moved = true;
	u.ahead = {{9, 0}};
	sim.Run(0, 20 * sps);
	KT1_CHECK(sim.failed.empty());
	u.route.moved = false;
	sim.Run(20 * sps + 1, 23 * sps - period);
	KT1_CHECK(sim.failed.empty());
	sim.Run(23 * sps - period + 1, 24 * sps);
	KT1_CHECK_EQ(sim.failed.size(), 1u);
	// shoved for over a minute it does end
	Sim shoved(sps);
	Unit& v = shoved.Mover(3, FOLLOWER);
	v.route.restClock = true;
	v.route.moved = true;
	shoved.Run(0, 12 * giveUp - 1);
	KT1_CHECK(shoved.failed.empty());
	shoved.Run(12 * giveUp, 12 * giveUp + period);
	KT1_CHECK_EQ(shoved.failed.size(), 1u);
}

KT1_RATE_CASE("ORD-TRK-STEP-TRAFFIC", "PTH-002-E: held up by passing traffic an order lasts, also as the way comes free; then its clocks run anew") {
	const auto held = [&](Sim& sim, bool on) -> Unit& {
		Unit& u = sim.Mover(3, FOLLOWER);
		u.route.waitsForTraffic = on;
		u.route.moved = true;                                     // jostled: only the clock by its place runs
		u.ahead = {{9, 5}};
		sim.Run(0, static_cast<Step>(sim.run.params.giveUp) * 2);
		KT1_CHECK(sim.failed.empty());
		u.ahead.clear();                                          // the last of them has passed
		return u;
	};
	Sim sim(testCase.StepsPerSecond());
	const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
	const Step freed = giveUp * 2 + 1;
	held(sim, true);
	sim.Run(freed, freed + giveUp - sim.run.params.period - 1);
	KT1_CHECK(sim.failed.empty());
	sim.Run(freed + giveUp - sim.run.params.period, freed + giveUp + sim.run.params.period);
	KT1_CHECK(sim.failed.size() == 1 && sim.failed[0].why == FailReason::NoProgress);
	// a friend that only stands ahead stops nothing
	Sim stands(testCase.StepsPerSecond());
	Unit& u = stands.Mover(3, FOLLOWER);
	u.route.waitsForTraffic = true;
	u.route.moved = true;
	u.ahead = {{9, 0}};
	stands.Run(0, giveUp);
	KT1_CHECK_EQ(stands.failed.size(), 1u);
	// switched off, the clock that ran on meanwhile ends the order at once
	Sim old(testCase.StepsPerSecond());
	held(old, false);
	old.Run(freed, freed + old.run.params.period);
	KT1_CHECK_EQ(old.failed.size(), 1u);
}

KT1_RATE_CASE("ORD-TRK-STEP-TRAFFIC-GOAL", "PTH-002-J: in the crowd at its own goal the clocks run on with a friend driving ahead; a step farther off they start again") {
	const auto endsAsItsClear = [&](float off) {
		Sim sim(testCase.StepsPerSecond());
		const Step giveUp = static_cast<Step>(sim.run.params.giveUp);
		Unit& u = sim.Mover(3, FOLLOWER);
		u.facts.x = 900 - (sim.run.params.ahead + sim.run.params.aheadRadius + off);
		u.route.waitsForTraffic = true;
		u.route.moved = true;
		u.ahead = {{9, 5}};
		sim.Run(0, giveUp * 2);
		KT1_CHECK(sim.failed.empty());                            // no end while the friend drives, in both
		u.ahead.clear();
		sim.Run(giveUp * 2 + 1, giveUp * 2 + 1 + sim.run.params.period);
		return !sim.failed.empty() && sim.failed[0].why == FailReason::NoProgress;
	};
	KT1_CHECK(endsAsItsClear(-1));
	KT1_CHECK(!endsAsItsClear(1));
}

KT1_RATE_CASE("ORD-TRK-STEP-FRESH", "a ground mover's new move brings a pass forward one step, once") {
	Sim sim(testCase.StepsPerSecond());
	NoteFresh(*sim.s, 3, LAND, 7);
	NoteFresh(*sim.s, 4, PLANE, 7);
	KT1_CHECK_EQ(sim.s->freshUnits.Size(), 1);
	sim.Pass(7);
	KT1_CHECK_EQ(sim.s->freshUnits.Size(), 1);
	sim.Pass(8);
	KT1_CHECK(sim.s->freshUnits.Empty());
	KT1_CHECK_EQ(sim.s->fresh[sim.s->SlotOf(3)], NO_STEP);
	// a unit destroyed before the pass still brings it forward, once
	NoteFresh(*sim.s, 3, LAND, 9);
	sim.s->Forget(3);
	KT1_CHECK(TrackingDue(10, !sim.s->freshUnits.Empty(), sim.run.params));
	sim.Pass(10);
	KT1_CHECK(sim.s->freshUnits.Empty() && sim.s->SlotOf(3) == KT1::Core::DenseIndex::NONE);
}
