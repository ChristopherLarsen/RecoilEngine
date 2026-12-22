/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// ORD-004 v13, cases Z1 to Z9: what a patrolling builder picks up, from where, in which order and when. The requirement's
// fixtures SF-ORD-4 and SF-ORD-4j, in elmos (8 to a map unit), against the fake world of the busy-unit turn.

#include "Game/KT1/Test/Orders/OrdersTurnRunFake.h"

namespace {

constexpr float MU = 8;
constexpr UnitId B = 2;                  // the builder
constexpr float FRIEND_HURT = 50;        // of 100: SF-ORD-4's 100 of 200
constexpr float CHECK_S = 0.5f;          // ord.patrol_check_interval

OrderView Leg(uint32_t tag, float x, float z) {
	OrderView v = Order(CommandKind::Patrol, tag, x * MU);
	v.numParams = 3;
	v.params[2] = z * MU;
	return v;
}

struct PatrolRig : Rig {
	TurnParams turn;
	explicit PatrolRig(int steps) : Rig(steps) {
		state.defs[DEF_BUILDER].guardScan = 10 * MU;
		params.repairThreshold = 0.7f;
		params.massGate = params.energyGate = 0.6f;
		turn = MakeTurnParams(OrdersConfig{});
		turn.patrolCheck = Rate::Every(CHECK_S);
	}
	// the queue's front patrol point is the one ahead, its last the one behind
	void Route(std::vector<OrderView> legs) { world.queues[B] = std::move(legs); }
	void Builder(float x, float z) { Put(B, DEF_BUILDER, 0, x * MU, z * MU); }
	void Wreck(int32_t id, float x, float z) {
		world.features[id] = {x * MU, z * MU};
		world.wreckIds.push_back(id);
	}
	void EndJob() { world.queues[B].erase(world.queues[B].begin()); }   // the job is done or was stopped; the patrol stays
	std::string Check() {                // one check with no delay: the job given, "" for none
		const size_t before = world.log.size();
		Actor a = At(0);
		CheckPatrol(a, B);
		return world.log.size() > before ? world.log.back() : std::string();
	}
	void Tick(Step now) {                // the builder's turn, checks when the turn says so
		TurnUnit u;
		u.unit = B;
		u.defId = DEF_BUILDER;
		u.own = Own(B);
		u.queueLen = static_cast<int32_t>(world.queues[B].size());
		SetTurnQueue(u, world.queues[B]);
		if (VisitUnit(state, turn, now, u).patrolCheck) {
			Actor a = At(now);
			CheckPatrol(a, B);
		}
	}
};

std::vector<OrderView> TwoPoints() { return {Leg(8, 40, 0), Leg(7, 0, 0)}; }

} // namespace

KT1_RATE_CASE("ORD-004-Z1", "R6: a wreck off the second leg only is taken on the second leg, not on the first") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.world.massShare = 0.2f;
	rig.Builder(10, 0);
	rig.Wreck(6, 44, 15);
	rig.Route({Leg(8, 40, 0), Leg(9, 40, 30), Leg(7, 0, 0)});
	KT1_CHECK_EQ(rig.Check(), std::string());
	rig.Builder(40, 0);
	rig.Route({Leg(9, 40, 30), Leg(7, 0, 0), Leg(8, 40, 0)});
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-004-Z2", "R6: the area has square ends, so a wreck past the end point's corner is taken") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.world.massShare = 0.2f;
	rig.Builder(20, 0);
	rig.Wreck(6, 48, 8);
	rig.Route(TwoPoints());
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-004-Z3", "R6: wrecks leading off the leg are taken nearest first up to the area's edge and no further") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.world.massShare = 0.2f;
	rig.Wreck(3, 12, 4);
	rig.Wreck(4, 14, 8);
	rig.Wreck(5, 16, 14);
	rig.Route(TwoPoints());
	rig.Builder(10, 0);
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1003"));
	rig.EndJob();
	rig.world.features.erase(3);
	rig.Builder(12, 4);
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1004"));
	rig.EndJob();
	rig.world.features.erase(4);
	rig.Builder(14, 8);                 // 6.3 from the third, well inside its scan radius
	KT1_CHECK_EQ(rig.Check(), std::string());
}

KT1_RATE_CASE("ORD-004-Z4", "R4: an enemy 5 away is reclaimed before a friend 4 away is repaired") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.Builder(20, 0);
	rig.Put(3, DEF_TANK, 0, 20 * MU, 4 * MU, FRIEND_HURT);
	rig.Put(5, DEF_TANK, 1, 20 * MU, -5 * MU);
	rig.Route(TwoPoints());
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 5"));
	rig.EndJob();
	rig.world.units.erase(5);
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-004-Z5", "R4: an enemy 6 away is reclaimed before a wreck 5 away") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.world.massShare = 0.2f;
	rig.Builder(20, 0);
	rig.Wreck(6, 20, 5);
	rig.Put(5, DEF_TANK, 1, 20 * MU, -6 * MU);
	rig.Route(TwoPoints());
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 5"));
	rig.EndJob();
	rig.world.units.erase(5);
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-004-Z6", "R1: the check that finds a wreck stops the builder; the reclaim begins one interval after that check") {
	PatrolRig rig(testCase.StepsPerSecond());
	const Step delay = rig.params.patrolDelay = Rate::Every(CHECK_S);
	rig.world.massShare = 0.2f;
	rig.Builder(10, 0);
	rig.Route(TwoPoints());
	Step now = 0;
	for (; now < 4 * delay; ++now) rig.Tick(now);
	KT1_CHECK(rig.world.log.empty());   // nothing to do yet
	rig.Wreck(6, 16, 4);
	Step held = -1, begun = -1;
	for (const Step placed = now; now <= placed + 4 * delay && begun < 0; ++now) {
		rig.Tick(now);
		if (held < 0 && !rig.world.log.empty()) {
			held = now;
			KT1_CHECK(held - placed <= delay);
			KT1_CHECK_EQ(rig.world.log.back(), std::string("hold 2"));
		}
		if (rig.world.log.size() == 2) begun = now;
	}
	KT1_CHECK_EQ(begun - held, delay);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-004-Z7", "R1: the next reclaim is picked in the tick the first ends and begins one interval later, not two") {
	PatrolRig rig(testCase.StepsPerSecond());
	const Step delay = rig.params.patrolDelay = Rate::Every(CHECK_S);
	rig.world.massShare = 0.2f;
	rig.Builder(10, 0);
	rig.Wreck(3, 12, 4);
	rig.Wreck(4, 15, 4);
	rig.Route(TwoPoints());
	Step now = 0;
	while (now < 10 * delay && (rig.world.log.empty() || rig.world.log.back() != "insert 2 reclaim 1003")) rig.Tick(now++);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	for (const Step until = now + 2 * delay + 1; now < until; ++now) rig.Tick(now);   // it works: no check
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	rig.EndJob();
	rig.world.features.erase(3);
	const Step ended = now;
	rig.Tick(now);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(3));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("hold 2"));
	KT1_CHECK_EQ(rig.state.pending[rig.state.SlotOf(B)].param, MAX_UNITS + 4);
	while (now < ended + 4 * delay && rig.world.log.size() == 3) rig.Tick(++now);
	KT1_CHECK_EQ(now - ended, delay);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1004"));
}

KT1_RATE_CASE("ORD-004-Z8", "R3, R5: a standing ally is repaired; a moving enemy and an enemy aircraft are left alone") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.Builder(20, 0);
	rig.Put(3, DEF_TANK, 0, 20 * MU, 4 * MU, FRIEND_HURT);
	rig.Put(5, DEF_TANK, 1, 21 * MU, 0);
	rig.Put(6, DEF_TANK, 1, 20 * MU, 1 * MU);
	rig.world.units[5].vx = 1;
	rig.world.units[6].airborne = true;
	rig.Route(TwoPoints());
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 repair 3"));
	rig.EndJob();
	rig.world.units[3].health = 100;
	KT1_CHECK_EQ(rig.Check(), std::string());
}

KT1_RATE_CASE("ORD-004-Z9", "R5: a wreck whose reclaim was cut short is not chosen again on that leg, and is on a later one") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.world.massShare = 0.2f;
	rig.Builder(20, 0);
	rig.Wreck(6, 36, 4);                // in the area of both legs
	rig.Route({Leg(8, 40, 0), Leg(9, 40, 30), Leg(7, 0, 0)});
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1006"));
	rig.EndJob();
	KT1_CHECK_EQ(rig.Check(), std::string());
	rig.Builder(40, 0);
	rig.Route({Leg(9, 40, 30), Leg(7, 0, 0), Leg(8, 40, 0)});
	KT1_CHECK_EQ(rig.Check(), std::string("insert 2 reclaim 1006"));
}

// Original: CUnitPatrolTask (requirement ORD-004 v14 R4, R6; the CG-17 engineer lane): the builder takes the lane's
// wrecks one after another, each found from where the last one left it, out to the last.
KT1_RATE_CASE("ORD-004-Y", "R4, R6: a lane of wrecks leading away from the leg is reclaimed in order to the last") {
	PatrolRig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].guardScan = 25 * MU;
	rig.world.massShare = 0.2f;
	const float lane[][2] = {{12, 2}, {18, 4}, {24, 6}, {30, 8}, {36, 10}, {42, 12}, {54, 20}};
	const int32_t wrecks = 7;
	for (int32_t i = 0; i < wrecks; ++i) rig.Wreck(3 + i, lane[i][0], lane[i][1]);
	rig.Route({Leg(8, 60, 0), Leg(7, 0, 0)});
	rig.Builder(2, 0);
	for (int32_t i = 0; i < wrecks; ++i) {
		KT1_CHECK_EQ(rig.Check(), "insert 2 reclaim " + std::to_string(1003 + i));
		rig.EndJob();
		rig.world.features.erase(3 + i);
		rig.Builder(lane[i][0], lane[i][1]);
	}
}
