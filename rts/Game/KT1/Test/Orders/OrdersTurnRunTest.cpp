/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core cases for the busy-unit turn's actions (Core/Orders/TurnRun.h): patrol, guard, assist, follow, reach and walk,
// against a fake world that logs every order given.

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Core/Orders/TurnRun.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/Orders/OrdersTurnRunFake.h"

KT1_RATE_CASE("ORD-ACT-PATROL", "a patrol engages the nearest seen enemy; on hold fire a builder repairs instead") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(5, DEF_TANK, 1, 300, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 1 attack 4"));
	KT1_CHECK_EQ(rig.Own(1).target, 4);
	// the step in front is the family's own: nothing more
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 150, 100, 50);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

// PARITY:faf-re CUnitPatrolTask.cpp:486-487, CUnitGuardTask.cpp:1651, CAcquireTargetTask.cpp:506-512, 576
KT1_RATE_CASE("ORD-ACT-HOLD-FIRE", "OR7: on hold fire a patrol and a guard take no enemy; an attack begun before stays") {
	for (const bool guard : {false, true}) {
		for (const bool holds : {false, true}) {
			Rig rig(testCase.StepsPerSecond());
			rig.Put(1, DEF_TANK, 0, 100, 100);
			rig.Put(2, DEF_TANK, 0, 120, 100);
			rig.Put(4, DEF_TANK, 1, 160, 100);
			rig.world.units[1].holdsFire = holds;
			const OrderView order = guard ? Order(CommandKind::Guard, 7, 2) : Order(CommandKind::Patrol, 7, 0);
			const auto check = [&](Actor& a) { if (guard) CheckGuard(a, 1, 2, 7); else CheckPatrol(a, 1); };
			const std::string attack = "insert 1 attack 4";
			rig.world.queues[1] = {order};
			Actor a = rig.At(0);
			check(a);
			const auto& log = rig.world.log;
			KT1_CHECK_EQ(std::find(log.begin(), log.end(), attack) != log.end(), !holds);
			if (holds) continue;
			rig.world.units[1].holdsFire = true;   // set in the fight
			const size_t before = log.size();
			check(a);
			KT1_CHECK_EQ(log.size(), before);
			KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
		}
	}
}

KT1_RATE_CASE("ORD-ACT-NO-RUSH", "DS-000268: a patrol and a guard pass over enemies outside the no-rush circle, and take them when it is over") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.area = {50, 100, 149};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.area = {};
	CheckPatrol(a, 1);
	KT1_CHECK(!rig.world.log.empty() && rig.world.log.back() == "insert 1 attack 4");

	Rig guard(testCase.StepsPerSecond());
	guard.Put(1, DEF_TANK, 0, 100, 100);
	guard.Put(2, DEF_TANK, 0, 120, 100);
	guard.Put(4, DEF_TANK, 1, 200, 100);
	guard.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	guard.world.area = {50, 100, 149};
	Actor g = guard.At(0);
	CheckGuard(g, 1, 2, 7);
	for (const std::string& line : guard.world.log) KT1_CHECK(line.find("attack") == std::string::npos);
	guard.world.area.radius = 150;            // it stands on the edge
	CheckGuard(g, 1, 2, 7);
	KT1_CHECK(!guard.world.log.empty() && guard.world.log.back() == "insert 1 attack 4");
}

KT1_RATE_CASE("ORD-ACT-FALSE-CONTACT", "IN2: a guard goes for a false contact whose jammer is in its scan; a patrol passes it over") {
	const auto world = [&](CommandKind kind, float jammerAt) {
		Rig rig(testCase.StepsPerSecond());
		rig.Put(1, DEF_TANK, 0, 100, 100);
		rig.Put(2, DEF_TANK, 0, 120, 100);
		rig.Put(4, DEF_TANK, 1, 200, 100);        // the false contact
		rig.Put(5, DEF_TANK, 1, jammerAt, 100);   // its jammer, which no weapon here can take
		rig.world.falseOf[4] = 5;
		rig.world.lanes[5] = -1;
		rig.world.queues[1] = {Order(kind, 7, kind == CommandKind::Guard ? 2 : 0)};
		Actor a = rig.At(0);
		if (kind == CommandKind::Guard) CheckGuard(a, 1, 2, 7); else CheckPatrol(a, 1);
		return std::count(rig.world.log.begin(), rig.world.log.end(), std::string("insert 1 attack 4"));
	};
	KT1_CHECK_EQ(world(CommandKind::Guard, 260), 1);
	KT1_CHECK_EQ(world(CommandKind::Guard, 460), 0);   // past the tank's reach of 300
	KT1_CHECK_EQ(world(CommandKind::Patrol, 260), 0);
}

KT1_RATE_CASE("ORD-ACT-PATROL-RETURN", "a periodic patrol scan cannot restart a detour outside the route limit") {
	Rig rig(testCase.StepsPerSecond());
	OrdersConfig config;
	config.patrol.pursuit_limit_mu = 10;
	rig.params = MakeActParams(config, MAX_UNITS, {Cos, Sin, Atan2});
	rig.params.patrolDelay = 0;   // a chosen job starts at once; ORD-ACT-PATROL-PENDING covers the delay
	auto left = Order(CommandKind::Patrol, 1, 100);
	auto right = Order(CommandKind::Patrol, 2, 300);
	left.numParams = right.numParams = 3;
	left.params[2] = right.params[2] = 100;
	rig.world.queues[1] = {left, right};
	rig.Put(1, DEF_TANK, 0, 200, 181);
	rig.Put(4, DEF_TANK, 1, 220, 180);
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[1].z = 180;
	rig.world.units[4].z = 181;
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[4].z = 180;
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
}

KT1_RATE_CASE("ORD-ACT-PATROL-CHASE", "RR-21 a chase ends past the unit's own return radius; a set 0 takes and keeps only what is in reach") {
	KT1_CHECK(!ChaseOver(600, 600, 5000, 100) && ChaseOver(601, 600, 0, 100));          // a tier 1 fighter's 75 map units
	KT1_CHECK(!ChaseOver(601, 1000, 0, 100));                                           // a tier 3 fighter's 125
	KT1_CHECK(ChaseOver(GUARD_RETURN_MU * 8 + 1, GUARD_RETURN_MU * 8, 0, 100));         // none named: the default
	KT1_CHECK(!ChaseOver(50, 0, 100, 100) && ChaseOver(0, 0, 101, 100));                // 0: by reach alone
	KT1_CHECK(!ChaseOver(1e6f, -1, 1e6f, 100));                                         // system off
	Rig rig(testCase.StepsPerSecond());
	rig.params.patrolDelay = 0;
	rig.params.pursuitLimit = 0;
	DefFacts& def = rig.state.defs[DEF_TANK];
	def.guardScan = 360;
	def.reach = 100;
	auto start = Order(CommandKind::Patrol, 1, 100);
	auto end = Order(CommandKind::Patrol, 2, 440);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 100;
	rig.world.queues[1] = {start, end};
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 1, 201, 100);
	Actor a = rig.At(0);
	def.amoveLeash = 0;
	CheckPatrol(a, 1);
	KT1_CHECK(rig.world.log.empty());                 // in its scan, out of its reach
	rig.world.units[2].x = 200;
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));    // in its reach
}

KT1_RATE_CASE("ORD-ACT-PATROL-SCAN", "11-078 scan radius, radar-only contacts and route filtering precede distance") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.pursuitLimit = 20;
	// PARITY:faf-re CUnitPatrolTask.cpp:735-811, 493-520: the box round the leg reaches the scan radius to each side. The unit stands 15 off
	// its route: the nearer enemy is 31 off it, the farther one 29
	rig.state.defs[DEF_TANK].guardScan = 30;
	rig.Put(1, DEF_TANK, 0, 200, 115);
	rig.Put(2, DEF_TANK, 1, 200, 131);
	rig.Put(3, DEF_TANK, 1, 220, 129);
	rig.world.radarOnly = 3;
	auto start = Order(CommandKind::Patrol, 1, 100);
	auto end = Order(CommandKind::Patrol, 2, 440);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 100;
	rig.world.queues[1] = {start, end};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3);
}

KT1_RATE_CASE("ORD-ACT-PATROL-ASIDE", "a patrol takes an enemy as far off its route as its own scan radius, also past the pursuit limit") {
	KT1_CHECK(PatrolAside(408, 572) == 572 && PatrolAside(408, 200) == 200);   // the scan radius, longer or shorter
	KT1_CHECK(PatrolAside(408, 0) == 408 && PatrolAside(0, 572) == 0);         // none of its own: the shared limit; no limit: none
	for (const float z : {150.0f, 459.0f, 461.0f}) {
		Rig rig(testCase.StepsPerSecond());
		rig.params.pursuitLimit = 20;
		rig.state.defs[DEF_TANK].guardScan = 360;
		rig.Put(1, DEF_TANK, 0, 200, 100);
		rig.Put(2, DEF_TANK, 1, 200, z);
		auto start = Order(CommandKind::Patrol, 1, 100);
		auto end = Order(CommandKind::Patrol, 2, 440);
		start.numParams = end.numParams = 3;
		start.params[2] = end.params[2] = 100;
		rig.world.queues[1] = {start, end};
		Actor a = rig.At(0);
		CheckPatrol(a, 1);
		KT1_CHECK_EQ(rig.world.log.empty(), z > 460);
	}
}

KT1_RATE_CASE("ORD-ACT-PATROL-ELIGIBLE", "11-106 invalid nearby jobs cannot mask an eligible one on the no-rush boundary") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 140, 100);
	rig.world.area = {100, 100, 50};
	rig.world.massShare = 0.1f;
	rig.world.features[1] = {151, 100};
	rig.world.features[2] = {100, 150};
	rig.world.yields[1] = rig.world.yields[2] = {20.0f, 0.0f};   // rocks (mass): energy is full, so a tree would not qualify
	rig.Put(2, DEF_TANK, 1, 141, 100);
	rig.Put(3, DEF_TANK, 1, 142, 100);
	rig.Put(4, DEF_TANK, 1, 143, 100);
	rig.world.units[2].dead = true;
	rig.world.units[3].airborne = true;
	rig.world.units[4].reclaimable = false;
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, MAX_UNITS + 2);
}

KT1_RATE_CASE("ORD-ACT-PATROL-RANK", "11-106 compare weighted squared distance across reclaim and repair jobs") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 1, 135, 100);
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3); // 35^2 * 0.5 < 20^2 * 2
}

KT1_RATE_CASE("ORD-ACT-PATROL-REPAIR", "11-128 skip allies being reclaimed and keep the patrol queued behind the repair") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 130, 100, 50);
	rig.world.queues[1] = {Order(CommandKind::Patrol, 1, 120)};
	rig.world.reclaiming = 2;
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3);
	KT1_CHECK(rig.world.queues[1].size() == 2 && rig.world.queues[1][1].kind == CommandKind::Patrol);
}

KT1_RATE_CASE("ORD-ACT-PATROL-ASSIST", "a patrolling builder helps build an allied unit under construction, below 0.9 of full health only") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.repairThreshold = 0.9f;
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 95);
	rig.Put(3, DEF_TANK, 0, 130, 100, 50);
	rig.world.units[2].beingBuilt = true;
	rig.world.units[3].beingBuilt = true;
	rig.world.queues[1] = {Order(CommandKind::Patrol, 1, 120)};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.Own(1).target, 3);
}

KT1_RATE_CASE("ORD-ACT-PATROL-RECLAIM", "a patrolling builder reclaims the nearest map object only with no energy and a full store") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.features[9] = {130, 100};
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(0));
	rig.world.energyEmpty = true;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	KT1_CHECK(rig.Own(2).kind == OwnKind::Reclaim);
}

KT1_RATE_CASE("ORD-ACT-PATROL-WALK-ROUND", "a patrolling builder on its walk round to its own reclaim takes no other work; with that step gone it looks again") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Move, 20, 90, true), Order(CommandKind::Move, 21, 95, true),
	                       Order(CommandKind::Reclaim, 22, 1009, true), Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {140, 100};
	rig.world.features[9] = {200, 100};
	rig.world.energyEmpty = true;
	const KT1::Core::DenseIndex::Slot slot = rig.state.SlotOf(2);
	rig.state.own[slot] = {22, OwnKind::Reclaim, 1009};
	ReachWalk& walk = rig.state.walk[slot];
	walk.active = true;
	walk.count = 2;
	walk.tags[0] = 20;
	walk.tags[1] = 21;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(0));
	KT1_CHECK_EQ(rig.Own(2).tag, 22u);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[slot] = {};
	walk = ReachWalk{};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-LEG-SET", "DS-000120: a map object chosen on this leg is not chosen again on it; a new leg starts the set again") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	auto leg = Order(CommandKind::Patrol, 7, 0);
	leg.numParams = 3;
	rig.world.queues[2] = {leg};
	rig.world.features[6] = {200, 100};
	rig.world.features[9] = {130, 100};
	rig.world.energyEmpty = true;
	rig.world.dropInserts = true;   // the reclaim was cut short
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	leg.params[0] = 300;
	rig.world.queues[2] = {leg};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-LEG-BOX", "DS-000085: the work is looked for in the box of the current leg, beyond the unit's own scan radius") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 0, 0);
	auto start = Order(CommandKind::Patrol, 7, 0);
	auto end = Order(CommandKind::Patrol, 8, 1000);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 0;
	rig.world.queues[2] = {end, start};   // the leg runs from `start` (last) to `end` (front)
	rig.world.features[6] = {1250, 250};  // in the box's corner (the leg's reach past its end and to its side), out of a rounded route
	rig.world.features[9] = {500, 400};   // off the leg
	rig.world.energyEmpty = true;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1006"));
}

KT1_RATE_CASE("ORD-ACT-FIGHT-LEG", "ORD-003 v3 R9: an engineer on an attack-move reclaims in the box from where it stood to the point, and its order stays") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.state.defs[DEF_BUILDER].guardScan = 200;
	rig.Put(2, DEF_BUILDER, 0, 1000, 0);
	auto fight = Order(CommandKind::Fight, 7, 2000);
	fight.numParams = 3;
	rig.world.queues[2] = {fight};
	rig.world.features[6] = {1900, 150};   // far ahead, beside the leg
	rig.world.features[8] = {700, 0};      // behind where the leg began, past the scan radius
	rig.world.features[9] = {1100, 250};   // too far to the side
	rig.world.wreckIds = {6, 8, 9};
	rig.world.massShare = 0.5f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	KT1_CHECK(rig.world.queues[2].size() == 2 && rig.world.queues[2][1].tag == 7u);
	// the leg keeps its start while the engineer moves; the object once chosen is not chosen again
	rig.world.queues[2] = {fight};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.units[2].x = 700;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	// a new attack-move begins a new leg where the engineer stands
	fight.tag = 8;
	rig.world.queues[2] = {fight};
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1008"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-NO-SWEEP", "DS-000246: a builder that a wreck has led off the route takes the next one in the box of the leg, not the nearest one outside it") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].guardScan = 208;
	rig.Put(2, DEF_BUILDER, 0, 400, 180);   // beside the route, farther from it than its build reach
	auto start = Order(CommandKind::Patrol, 7, 0);
	auto end = Order(CommandKind::Patrol, 8, 800);
	start.numParams = end.numParams = 3;
	start.params[2] = end.params[2] = 0;
	rig.world.queues[2] = {end, start};
	rig.world.features[6] = {400, 300};     // within its own scan radius, off the route
	rig.world.features[9] = {250, 190};     // farther from it, in the box of the leg
	rig.world.wreckIds = {6, 9};
	rig.world.massShare = 0.2f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	rig.world.queues[2] = {end, start};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.features.erase(9);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));   // nothing in the box: it goes on with the route
}

KT1_RATE_CASE("ORD-ACT-REACH-OFF-ROUTE", "DS-000246: on patrol a wreck with no working spot near the route is dropped; an ordered reclaim of it walks there") {
	const int steps = testCase.StepsPerSecond();
	for (const bool patrol: {true, false}) {
		Rig rig(steps);
		rig.state.defs[DEF_BUILDER].guardScan = 208;
		rig.Put(2, DEF_BUILDER, 0, 400, 340);
		auto start = Order(CommandKind::Patrol, 7, 0);
		auto end = Order(CommandKind::Patrol, 8, 800);
		start.numParams = end.numParams = 3;
		start.params[2] = end.params[2] = 0;
		rig.world.queues[2] = {Order(CommandKind::Reclaim, 30, 1006, patrol)};
		if (patrol) {
			rig.world.queues[2].push_back(end);
			rig.world.queues[2].push_back(start);
		}
		rig.world.features[6] = {400, 460};
		rig.world.wreckIds = {6};
		rig.world.massShare = 0.2f;
		Actor first = rig.At(0);
		CheckReach(first, 2, CommandKind::Reclaim, 1006);
		KT1_CHECK(rig.world.log.empty());   // the first look only records
		Actor later = rig.At(steps);
		CheckReach(later, 2, CommandKind::Reclaim, 1006);
		KT1_CHECK_EQ(rig.state.walk[rig.state.SlotOf(2)].active, !patrol);
		KT1_CHECK(!rig.world.log.empty());
		if (patrol && !rig.world.log.empty())
			KT1_CHECK_EQ(rig.world.log.back(), std::string("remove 2 30"));
	}
}

KT1_RATE_CASE("ORD-ACT-REACH-AT-WORK", "a builder reclaiming from the far end of its reach is not stalled: no walk round, and a patrol keeps the wreck") {
	const int steps = testCase.StepsPerSecond();
	for (const bool patrol: {true, false}) {
		for (const bool working: {true, false}) {
			Rig rig(steps);
			rig.state.defs[DEF_BUILDER].guardScan = 208;
			rig.Put(2, DEF_BUILDER, 0, 400, 340);
			auto start = Order(CommandKind::Patrol, 7, 0);
			auto end = Order(CommandKind::Patrol, 8, 800);
			start.numParams = end.numParams = 3;
			start.params[2] = end.params[2] = 0;
			rig.world.queues[2] = {Order(CommandKind::Reclaim, 30, 1006, patrol)};
			if (patrol) {
				rig.world.queues[2].push_back(end);
				rig.world.queues[2].push_back(start);
			}
			rig.world.features[6] = {400, 460};
			rig.world.atWork[2] = {6, working};   // the unit of the same number is another target
			for (int second = 0; second <= 3; second++) {
				Actor a = rig.At(second * steps);
				CheckReach(a, 2, CommandKind::Reclaim, 1006);
			}
			KT1_CHECK_EQ(rig.world.log.empty(), working);
			KT1_CHECK(!working || (!rig.state.stall[rig.state.SlotOf(2)].active && !rig.state.walk[rig.state.SlotOf(2)].active));
		}
	}
}

KT1_RATE_CASE("ORD-ACT-PATROL-PENDING", "DS-000245: a job chosen on patrol starts one check later; only a unit that will reclaim stands still until then") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.patrolDelay = Rate::Every(OrdersConfig{}.patrol.patrol_check_s);
	const Step delay = rig.params.patrolDelay;
	KT1_CHECK(delay > 1);
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	const auto slot = rig.state.SlotOf(2);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[9] = {130, 100};
	rig.world.features[6] = {200, 100};
	rig.world.energyEmpty = true;
	Actor first = rig.At(10);
	CheckPatrol(first, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("hold 2"));
	KT1_CHECK(rig.state.pending[slot].active && rig.state.pending[slot].param == 1009);
	KT1_CHECK_EQ(rig.state.nextCheck[slot], 10 + delay);
	KT1_CHECK(rig.Own(2).kind == OwnKind::None);
	Actor start = rig.At(10 + delay);
	CheckPatrol(start, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	KT1_CHECK(!rig.state.pending[slot].active && rig.Own(2).kind == OwnKind::Reclaim);

	// the job has ended: the same check chooses the next one. Its target goes before the start: a fresh choice at once
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[slot] = {};
	rig.world.features.erase(9);
	Actor next = rig.At(100);
	CheckPatrol(next, 2);
	KT1_CHECK_EQ(rig.state.pending[slot].param, 1006);
	rig.world.features.erase(6);
	rig.world.features[5] = {150, 100};
	Actor gone = rig.At(100 + delay);
	CheckPatrol(gone, 2);
	KT1_CHECK_EQ(rig.state.pending[slot].param, 1005);
	KT1_CHECK_EQ(rig.state.nextCheck[slot], 100 + 2 * delay);

	// a repair waits as well, but the unit walks on
	rig.world.features.clear();
	rig.world.energyEmpty = false;
	rig.state.pending[slot] = {};
	rig.world.log.clear();
	rig.Put(3, DEF_TANK, 0, 150, 100, 50);
	Actor repair = rig.At(200);
	CheckPatrol(repair, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK(rig.state.pending[slot].active && rig.state.pending[slot].kind == CommandKind::Repair);
	Actor go = rig.At(200 + delay);
	CheckPatrol(go, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-GATE", "below the mass gate the wreck is reclaimed and nothing is repaired; above it the other way") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 50);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.wreckIds = {6};
	rig.world.massShare = 0.2f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1006"));
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.massShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-V6", "ORD-004 v6: no repair at the mass gate, one above it, the energy gate, enemies at any mass, no neutral") {
	Rig rig(testCase.StepsPerSecond());
	rig.params.massGate = 0.77f;   // the configured repair/sweep gate under test; the reclaim near-full share is fixed at 0.75
	rig.params.energyGate = 0.705f;
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 50);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {200, 100};
	rig.world.wreckIds = {6};
	Actor a = rig.At(0);
	const auto Fresh = [&]() { rig.state.own[rig.state.SlotOf(2)] = {}; rig.world.log.clear(); };
	// PARITY: CUnitPatrolTask.cpp:575-578, 674: exactly at the gate (0.77) the store is not near full, so there is no repair
	rig.world.massShare = 0.77f;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	rig.world.massShare = 0.78f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
	KT1_CHECK(PatrolWorkFor(0.77f, 1, false, 0.77f, 0.705f).wrecks);
	KT1_CHECK(!PatrolWorkFor(0.78f, 1, false, 0.77f, 0.705f).wrecks);
	KT1_CHECK(!PatrolWorkFor(0.77f, 1, false, 0.77f, 0.705f).repair && PatrolWorkFor(0.78f, 1, false, 0.77f, 0.705f).repair);
	// energy at 0.70: no repair; the wreck below the gate is still reclaimed
	Fresh();
	rig.world.energyShare = 0.70f;
	rig.world.massShare = 0.5f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	// energy at 0.71 (open: the build repairs) and mass full: the repair
	Fresh();
	rig.world.energyShare = 0.71f;
	rig.world.massShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 repair 3"));
	// a standing enemy is reclaimed with the mass store full; a neutral one is not
	rig.world.units.erase(3);
	rig.world.features.clear();
	rig.Put(5, DEF_TANK, 1, 140, 100);
	rig.world.units[5].neutral = true;
	Fresh();
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[5].neutral = false;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 5"));
	// a rock below the gate is reclaimed, not above it
	rig.world.units.erase(5);
	rig.world.features[9] = {130, 100};
	rig.world.yields[9] = {20.0f, 0.0f};
	Fresh();
	rig.world.massShare = 0.9f;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	rig.world.massShare = 0.5f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
}

KT1_RATE_CASE("ORD-ACT-PATROL-EDGE", "one float step below, at and above 75 % of a store and 90 % of health: the job and the target the builder takes") {
	// PARITY: CUnitPatrolTask.cpp:575-578 (near full: stored > max x 0.75), 631-640 (a prop only for a store that is not near
	// full), 674-675 (an ally only with both stores near full, and not at health >= max x 0.9)
	Rig rig(testCase.StepsPerSecond());
	rig.params.massGate = rig.params.energyGate = 0.75f;
	rig.params.repairThreshold = 0.9f;
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100);       // the ally: nearest, of 100 health
	rig.world.features[6] = {200, 100};      // a wreck: mass only
	rig.world.wreckIds = {6};
	rig.world.features[9] = {190, 100};      // a tree: energy only
	rig.world.yields[6] = {20.0f, 0.0f};
	rig.world.yields[9] = {0.0f, 20.0f};
	const float under = std::nextafter(0.75f, 0.0f), at = 0.75f, over = std::nextafter(0.75f, 1.0f);
	const float hurt = std::nextafter(90.0f, 0.0f), edge = 90, sound = std::nextafter(90.0f, 100.0f);
	constexpr int NONE = 0, ALLY = 3, WRECK = MAX_UNITS + 6, TREE = MAX_UNITS + 9;
	struct Row { float mass, energy, health; int target; };
	const Row rows[] = {
		// mass across its edge, energy full, the ally below 90 %
		{under, 1, hurt, WRECK}, {at, 1, hurt, WRECK}, {over, 1, hurt, ALLY},
		// the same with the ally at and above 90 %: no repair, and above the edge nothing at all
		{under, 1, edge, WRECK}, {at, 1, edge, WRECK}, {over, 1, edge, NONE},
		{under, 1, sound, WRECK}, {at, 1, sound, WRECK}, {over, 1, sound, NONE},
		// energy across its edge, mass full
		{1, under, hurt, TREE}, {1, at, hurt, TREE}, {1, over, hurt, ALLY},
		// both stores together
		{under, under, hurt, TREE}, {at, at, hurt, TREE}, {over, over, hurt, ALLY},
	};
	for (const Row& row : rows) {
		rig.state.own[rig.state.SlotOf(2)] = {};
		rig.state.picks[rig.state.SlotOf(2)] = {};
		rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
		rig.world.log.clear();
		rig.world.massShare = row.mass;
		rig.world.energyShare = row.energy;
		rig.world.units[3].health = row.health;
		Actor a = rig.At(0);
		CheckPatrol(a, 2);
		const std::vector<OrderView>& queue = rig.world.queues[2];
		KT1_CHECK(queue.back().kind == CommandKind::Patrol);       // the patrol stays behind the job
		if (row.target == NONE) {
			KT1_CHECK(rig.world.log.empty() && queue.size() == 1 && rig.Own(2).kind == OwnKind::None);
			continue;
		}
		const bool repair = row.target == ALLY;
		KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
		KT1_CHECK(rig.Own(2).kind == (repair ? OwnKind::Repair : OwnKind::Reclaim));
		KT1_CHECK_EQ(int(rig.Own(2).target), row.target);
		KT1_CHECK(queue.size() == 2 && queue.front().kind == (repair ? CommandKind::Repair : CommandKind::Reclaim));
		KT1_CHECK_EQ(int(queue.front().params[0]), row.target);
	}
}

KT1_RATE_CASE("ORD-ACT-PATROL-TREE-ENERGY", "L20174 parity: mass store full, energy store with room: a tree (energy) is reclaimed, a wreck (mass) is not") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.world.features[6] = {120, 100};   // a wreck, nearer
	rig.world.wreckIds = {6};
	rig.world.features[9] = {150, 100};   // a tree
	rig.world.massShare = 1;
	rig.world.energyShare = 0.12f;
	Actor a = rig.At(0);
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	// both stores near full: neither
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	rig.world.energyShare = 0.9f;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.5f, 0.5f, false, 0.77f, 0.705f), 0, 0));    // both roomy: anything
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.5f, 0.9f, false, 0.77f, 0.705f), 0, 40));  // only energy, energy near full
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.5f, 0.9f, false, 0.77f, 0.705f), 60, 0));   // mass with mass room
}

KT1_RATE_CASE("ORD-ACT-PATROL-RECLAIM-STORES", "L20174 brief: tree 1 mass / 11.33 energy, wreck 60 mass; each store level picks the right features") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(2, DEF_BUILDER, 0, 100, 100);
	const auto Reset = [&]() {
		rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
		rig.world.features.clear();
		rig.world.features[6] = {120, 100};   // the wreck, nearer
		rig.world.features[9] = {150, 100};   // the tree
		rig.state.own[rig.state.SlotOf(2)] = {};
		rig.state.picks[rig.state.SlotOf(2)] = {};
		rig.world.log.clear();
	};
	rig.world.wreckIds = {6};
	rig.world.yields[6] = {60.0f, 0.0f};
	rig.world.yields[9] = {1.0f, 11.33f};
	Actor a = rig.At(0);
	// mass full, energy 12%: the tree, not the wreck
	Reset();
	rig.world.massShare = 1; rig.world.energyShare = 0.12f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 2 reclaim 1009"));
	// both stores full: neither
	Reset();
	rig.world.massShare = 1; rig.world.energyShare = 1;
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	// both stores low: the nearer wreck, then the tree, then the patrol resumes with nothing left
	Reset();
	rig.world.massShare = 0.1f; rig.world.energyShare = 0.1f;
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1006"));
	rig.world.features.erase(6);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	CheckPatrol(a, 2);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 2 reclaim 1009"));
	rig.world.features.erase(9);
	rig.world.queues[2] = {Order(CommandKind::Patrol, 7, 0)};
	rig.state.own[rig.state.SlotOf(2)] = {};
	rig.world.log.clear();
	CheckPatrol(a, 2);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK_EQ(rig.world.queues[2].size(), size_t(1));
	KT1_CHECK(rig.world.queues[2][0].kind == CommandKind::Patrol);
}

KT1_RATE_CASE("ORD-PATROL-NEAR-FULL-PER-RESOURCE", "near-full is per store and the same for both: above 0.75 of storage (parity, owner 2026-12-18)") {
	// energy alone (mass full): an energy-only tree qualifies at 0.75, not at 0.76
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(1, 0.75f, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(1, 0.76f, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(1, 0, true, 0.75f, 0.705f), 0, 11.33f));   // empty energy store
	// mass alone (energy full): a mass-only wreck qualifies at 0.75, not at 0.76
	KT1_CHECK(WorthReclaiming(PatrolWorkFor(0.75f, 1, false, 0.75f, 0.705f), 60, 0));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.76f, 1, false, 0.75f, 0.705f), 60, 0));
	// each store's room counts only for its own resource
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(0.5f, 1, false, 0.75f, 0.705f), 0, 11.33f));
	KT1_CHECK(!WorthReclaiming(PatrolWorkFor(1, 0.5f, false, 0.75f, 0.705f), 60, 0));
}

KT1_RATE_CASE("ORD-ACT-GUARD-GONE", "the guarded unit gone: the own step and the guard order are removed") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.world.queues[1] = {Order(CommandKind::Attack, 9, 5, true), Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {9, OwnKind::Attack, 5};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	KT1_CHECK_EQ(rig.world.log[0], std::string("remove 1 9"));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 7"));
}

KT1_RATE_CASE("ORD-ACT-GUARD-LEASH", "a guard chasing past its return radius drops the target; inside it keeps the chase") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_TANK].guardReturn = 300;
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 300, 100);    // 200 from the guard: inside
	rig.world.queues[1] = {Order(CommandKind::Attack, 9, 5, true), Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {9, OwnKind::Attack, 5};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.empty());
	rig.world.units[2].x = 500;           // 400 from the guard: past the leash
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(!rig.world.log.empty());
	KT1_CHECK_EQ(rig.world.log[0], std::string("remove 1 9"));
	KT1_CHECK(rig.Own(1).kind != OwnKind::Attack);
	KT1_CHECK(BeyondLeash(51, 50) && !BeyondLeash(50, 50) && !BeyondLeash(1000, 0));
}

KT1_RATE_CASE("ORD-ACT-GUARD-LEASH-BACK", "a guard is back within the charge's footprint and half its scan radius before it takes the next enemy") {
	for (const int32_t charge: {DEF_TANK, DEF_FACTORY, DEF_BUILDER}) {
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_TANK].guardReturn = 300;
		rig.state.defs[DEF_TANK].guardScan = 200;   // in place within 100 and the charge's side, 20
		rig.state.defs[charge].halfX = rig.state.defs[charge].halfZ = 10;
		rig.Put(1, DEF_TANK, 0, 100, 100);
		rig.Put(2, charge, 0, 500, 100);      // 400 away: past the leash
		rig.Put(5, DEF_TANK, 1, 160, 100);
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		Actor a = rig.At(0);
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(rig.Own(1).kind != OwnKind::Attack);
		rig.world.units[2].x = 300;           // 200 away: inside the leash, not in place
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(rig.Own(1).kind != OwnKind::Attack);
		rig.world.units[2].x = 215;           // 115 away
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(!rig.world.log.empty() && rig.world.log.back() == "insert 1 attack 5");
	}
	{                                         // a leash shorter than half the scan radius: none past it, so no pick is dropped and retaken
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_TANK].guardReturn = 120;
		rig.state.defs[DEF_TANK].guardScan = 1400;
		rig.Put(1, DEF_TANK, 0, 100, 100);
		rig.Put(2, DEF_FACTORY, 0, 300, 100);
		rig.Put(5, DEF_TANK, 1, 160, 100);
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		Actor a = rig.At(0);
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(rig.Own(1).kind != OwnKind::Attack);
		rig.world.units[2].x = 200;
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
	}
	FollowFacts f;                            // a guard with a slot goes by it
	f.guardScan = 200;
	f.ux = 250;
	KT1_CHECK(!GuardInPlace(f, GuardParams{}));
	f.hasRing = true;
	f.ringDx = 160;
	KT1_CHECK(GuardInPlace(f, GuardParams{}));
	f.ux = 0;
	KT1_CHECK(!GuardInPlace(f, GuardParams{}));
}

KT1_RATE_CASE("ORD-ACT-GUARD-SLOT", "IN2: a guard with a slot walks to it, and past the engine's own step beside its charge; an aircraft's hold goes by its charge") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_TANK].guardScan = 200;
	rig.state.defs[DEF_TANK].Set(DefFlag::CanMove, true);
	rig.Put(1, DEF_TANK, 0, 160, 100);
	rig.Put(2, DEF_TANK, 0, 100, 100);
	rig.world.rings[1] = {2, 0, 80, false};
	rig.world.queues[1] = {Order(CommandKind::Move, 11, 100, true), Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow && rig.world.queues[1][0].params[0] == 100 && rig.world.queues[1][0].params[2] == 180);
	const size_t given = rig.world.log.size();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.size() == given);        // on its way
	KT1_CHECK(rig.world.reaims.empty());             // its first walk is told to all
	rig.world.rings[1].dx = 16;                      // the slot has moved two cells
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.queues[1][0].params[0] == 116 && rig.world.queues[1].size() == 3);
	KT1_CHECK(rig.world.log.size() == given + 2);    // KT1GuardQuiet: the same two orders, marked as a walk aimed anew
	KT1_CHECK(rig.world.reaims.size() == 1 && rig.world.reaims[0] == 1 && !rig.world.aiming);

	// 101 from the charge, 21 from its slot: with half the scan 40 and a side of 0 a tank picks, an aircraft does not
	for (const bool air: {false, true}) {
		Rig b(testCase.StepsPerSecond());
		b.state.defs[DEF_TANK].guardScan = 80;
		b.state.defs[DEF_TANK].Set(DefFlag::CanFly, air);
		b.Put(1, DEF_TANK, 0, 201, 100);
		b.Put(2, DEF_FACTORY, 0, 100, 100);
		b.Put(5, DEF_TANK, 1, 230, 100);
		b.world.rings[1] = {2, 80, 0, false};
		b.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		Actor c = b.At(0);
		CheckGuard(c, 1, 2, 7);
		KT1_CHECK((b.Own(1).kind == OwnKind::Attack) == !air);
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-SPOT", "IN2: an engineer stays within twice its build distance of its charge; farther, it walks to a spot of its own beside it") {
	Rig rig(testCase.StepsPerSecond());
	DefFacts& def = rig.state.defs[DEF_BUILDER];      // twice its build distance: 160
	def.Set(DefFlag::Engineer, true);
	def.halfX = def.halfZ = 8;
	rig.state.defs[DEF_FACTORY].halfX = rig.state.defs[DEF_FACTORY].halfZ = 40;
	rig.Put(1, DEF_BUILDER, 0, 250, 100);
	rig.Put(2, DEF_FACTORY, 0, 100, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	const auto& work = rig.state.guardWork[rig.state.SlotOf(1)];
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.empty());                // 150 away: no walk
	rig.world.units[1].x = 270;
	CheckGuard(a, 1, 2, 7);
	// rings 32 apart: the first is inside the factory's 48, the second has its spots at 64
	KT1_CHECK(work.anchored && work.ax == 164 && work.az == 100);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow && rig.world.queues[1][0].params[0] == 164);
	const size_t given = rig.world.log.size();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.size() == given);

	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};   // that spot is taken: the next nearest of the ring
	rig.state.own[rig.state.SlotOf(1)] = OwnStep{};
	rig.state.guardWork[rig.state.SlotOf(1)].anchored = false;
	rig.world.blocked = {{164, 100}};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(work.anchored && work.ax == 164 && (work.az == 68 || work.az == 132));

	// beside a driving charge it goes by its spot: no walk until the charge is that far from the spot
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = OwnStep{};
	rig.world.units[1].x = 200;
	rig.world.units[2].x = 10;
	rig.world.units[2].vx = -2;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.queues[1].size() == 1);      // 190 from its charge, its spot 157
	rig.world.units[2].x = 0;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.queues[1].size() == 2 && work.ax == 64);
}

KT1_RATE_CASE("ORD-ACT-GUARD-LEASH-3D", "a guard's leash counts the height between it and its charge") {
	for (const float up: {200.0f, 240.0f}) {      // 160 along: 256 and 288 away
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_TANK].guardReturn = 270;
		rig.state.defs[DEF_TANK].guardScan = 400;
		rig.Put(1, DEF_TANK, 0, 100, 100);
		rig.Put(2, DEF_TANK, 0, 260, 100);
		rig.Put(5, DEF_TANK, 1, 160, 100);
		rig.world.units[2].y = up;
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		Actor a = rig.At(0);
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK((rig.Own(1).kind == OwnKind::Attack) == (up < 220));
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-ASIDE", "a guard's attack behind a step aside from a building site stands: no second attack ahead of the step") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.Put(5, DEF_TANK, 1, 160, 100);
	rig.world.queues[1] = {Order(CommandKind::Move, 11, 0, true), Order(CommandKind::Attack, 9, 5, true), Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {9, OwnKind::Attack, 5};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.empty());
	KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
	rig.world.queues[1].erase(rig.world.queues[1].begin() + 1);   // the attack is gone: the guard looks again
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(!rig.world.log.empty() && rig.world.log.back() == "insert 1 attack 5");
}

KT1_RATE_CASE("ORD-ACT-GUARD-REPAIR", "a builder repairs the damaged guarded unit and notes it") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 40);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 2"));
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], 2);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair);
}

// PARITY:faf-re CUnitGuardTask.cpp:1815-1855, 1263-1291
KT1_RATE_CASE("ORD-ACT-GUARD-LEAD-WORK-FIRST", "OR2b: the damaged lead's new structure or reclaim comes before mending it, a job the guard cannot do does not") {
	const auto start = [](Rig& rig, const OrderView& work) {
		rig.state.defs[DEF_BUILDER].Set(DefFlag::IsBuilder, true);
		rig.Put(1, DEF_BUILDER, 0, 100, 100);
		rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
		rig.Put(5, DEF_TANK, 1, 160, 100);
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		rig.world.queues[2] = {work};
		Actor a = rig.At(0);
		CheckGuard(a, 1, 2, 7);
		return rig.world.log.empty() ? std::string() : rig.world.log.back();
	};
	OrderView build = Order(CommandKind::Build, 9, 400);
	build.id = -42;
	build.numParams = 4;
	{
		Rig rig(testCase.StepsPerSecond());
		KT1_CHECK_EQ(start(rig, build), std::string("insert 1 build 400"));
		const size_t looks = rig.world.log.size();
		const uint32_t tag = rig.Own(1).tag;
		for (int step = 1; step <= 4; ++step) {   // the building stays in front while the lead's order stands
			Actor a = rig.At(step);
			if (step % 2 == 0) CheckGuard(a, 1, 2, 7);
			else KT1_CHECK(CheckAssist(a, 1, 2));
			KT1_CHECK_EQ(rig.world.log.size(), looks);
			KT1_CHECK(rig.Own(1).kind == OwnKind::Assist && rig.Own(1).tag == tag);
			KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
		}
		rig.world.queues[2].clear();                // the lead's order is gone: so is the copy, and it mends
		Actor a = rig.At(5);
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 2"));
		KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	}
	{
		Rig rig(testCase.StepsPerSecond());
		KT1_CHECK_EQ(start(rig, Order(CommandKind::Reclaim, 9, 5)), std::string("insert 1 reclaim 5"));
	}
	{
		Rig rig(testCase.StepsPerSecond());
		rig.world.notBuildable = -42;      // a higher tier's building, or a mobile giant
		KT1_CHECK_EQ(start(rig, build), std::string("insert 1 repair 2"));
		KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	}
	{
		Rig rig(testCase.StepsPerSecond());  // it mends already: the lead's new order takes it off
		rig.world.notBuildable = -42;
		start(rig, build);
		rig.world.notBuildable = 0;
		Actor a = rig.At(1);
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 build 400"));
		KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-LEAD-WORK-STAYS", "OR2b: beside its damaged lead the guard keeps the lead's building or reclaim in front, whatever repair the engine puts there") {
	OrderView build = Order(CommandKind::Build, 9, 400);
	build.id = -42;
	build.numParams = 4;
	for (const OrderView& work: {build, Order(CommandKind::Reclaim, 9, 5)}) {
		for (const bool mendsFirst: {false, true}) {   // the lead's order comes with the guard's, or while the guard mends
			Rig rig(testCase.StepsPerSecond());
			rig.state.defs[DEF_BUILDER].Set(DefFlag::IsBuilder, true);
			rig.Put(1, DEF_BUILDER, 0, 100, 100);
			rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
			rig.Put(5, DEF_TANK, 1, 160, 100);
			rig.world.engineMends = true;
			rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
			rig.world.Mend(1);
			KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
			if (mendsFirst) {
				Actor a = rig.At(0);
				CheckGuard(a, 1, 2, 7);
				KT1_CHECK(rig.Own(1).kind == OwnKind::Repair);
			}
			rig.world.queues[2] = {work};
			uint32_t tag = 0;
			for (int step = 1; step <= 5; ++step) {
				Actor a = rig.At(step);
				if (step % 2 == 1) CheckGuard(a, 1, 2, 7);
				else KT1_CHECK(CheckAssist(a, 1, 2));
				const std::vector<OrderView>& queue = rig.world.queues[1];
				KT1_CHECK_EQ(queue.size(), size_t(2));
				KT1_CHECK(!queue.empty() && queue[0].kind == work.kind);
				KT1_CHECK(rig.Own(1).kind == OwnKind::Assist);
				if (step == 1) tag = rig.Own(1).tag;
				KT1_CHECK_EQ(rig.Own(1).tag, tag);
			}
		}
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-NATIVE-REPAIR", "an engine repair of the guarded builder is adopted once, then released for its site") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Repair, 8, 2, true), Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	const auto slot = rig.state.SlotOf(1);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).tag == 8u);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], 2);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.25f;
	rig.world.building[2] = 3;
	rig.world.queues[2] = {Order(CommandKind::Build, 9, 140)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist && rig.Own(1).target == 3);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], NO_UNIT);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK_EQ(rig.world.queues[1].back().tag, 7u);
}

KT1_RATE_CASE("ORD-ACT-GUARD-UNFINISHED", "playtest 12-31, 20: a guard of an unfinished building builds it until it is done, whether the engine's repair came first or not") {
	for (const bool engineFirst: {false, true}) {
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
		rig.state.defs[DEF_BUILDER].Set(DefFlag::CanMove, true);
		rig.Put(1, DEF_BUILDER, 0, 100, 100);
		rig.Put(2, DEF_TANK, 0, 120, 100, 50);
		rig.world.units[2].beingBuilt = true;
		rig.world.units[2].build = 0.5f;
		rig.world.upgrading = 2;
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		if (engineFirst)
			rig.world.queues[1].insert(rig.world.queues[1].begin(), Order(CommandKind::Repair, 8, 2, true));
		uint32_t tag = 0;
		for (int step = 0; step < 6; ++step) {
			Actor a = rig.At(step);
			CheckGuard(a, 1, 2, 7);
			const std::vector<OrderView>& queue = rig.world.queues[1];
			KT1_CHECK_EQ(queue.size(), size_t(2));
			KT1_CHECK(queue.front().kind == CommandKind::Repair && queue.front().params[0] == 2.0f);
			KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).tag == queue.front().tag);
			KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], NO_UNIT);
			if (step == 0) tag = queue.front().tag;
			KT1_CHECK_EQ(queue.front().tag, tag);   // one step, never taken away: its work starts once
		}
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-FACTORY-SITE", "L20908: the engine's repair of a guarded factory's site is adopted, never doubled") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_FACTORY, 0, 120, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 20);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.2f;
	rig.world.building[2] = 3;
	rig.world.queues[1] = {Order(CommandKind::Repair, 8, 3, true), Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	for (int turn = 0; turn < 3; ++turn) {
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK(rig.world.log.empty());
		KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
		KT1_CHECK(rig.Own(1).tag == 8u && rig.Own(1).target == 3);
	}
}

KT1_RATE_CASE("ORD-ACT-GUARD-FACTORY-AT-ONCE", "PARITY:faf-re CUnitGuardTask.cpp:1407-1416, 1861-1865: a guard takes up its factory's new product at its next check") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_FACTORY, 0, 120, 100);
	rig.Put(3, DEF_TANK, 0, 120, 100, 20);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.01f;
	rig.world.building[2] = 3;
	rig.Put(4, DEF_TANK, 0, 130, 100, 50);    // damaged and near the factory: not its business
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	for (int turn = 0; turn < 3; ++turn) {
		CheckGuard(a, 1, 2, 7);
		KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
		KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 3);
		KT1_CHECK_EQ(rig.world.queues[1][0].tag, rig.Own(1).tag);
		KT1_CHECK_EQ(rig.world.queues[1][1].tag, 7u);
	}
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], NO_UNIT);
}

KT1_RATE_CASE("ORD-ACT-GUARD-ONE-REPAIR", "the guard's repair of its charge replaces the engine's repair of the site in it; a player's own repair stays") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_FACTORY, 0, 120, 100, 60);    // PARITY:faf-re CUnitGuardTask.cpp:1387-1389: the damaged charge comes first
	rig.Put(3, DEF_TANK, 0, 160, 100, 20);
	rig.world.units[3].beingBuilt = true;
	rig.Put(4, DEF_TANK, 0, 130, 100, 50);    // damaged and near the factory: not its business
	rig.world.queues[1] = {Order(CommandKind::Repair, 8, 3, true), Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	KT1_CHECK_EQ(rig.world.queues[1][0].tag, rig.Own(1).tag);
	KT1_CHECK_EQ(rig.world.queues[1][1].tag, 7u);
	rig.state.own[rig.state.SlotOf(1)] = OwnStep{};
	rig.world.queues[1] = {Order(CommandKind::Repair, 9, 3), Order(CommandKind::Guard, 7, 2)};
	CheckGuard(a, 1, 2, 7);
	const auto& left = rig.world.queues[1];
	KT1_CHECK(std::any_of(left.begin(), left.end(), [](const OrderView& c) { return c.tag == 9u; }));
}

KT1_RATE_CASE("ORD-ACT-GUARD-BUILD-FOCUS", "a guard helps the damaged builder's site, then resumes repair") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100, 40);
	rig.Put(3, DEF_TANK, 0, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	const auto slot = rig.state.SlotOf(1);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	rig.world.units[3].beingBuilt = true;
	rig.world.units[3].build = 0.25f;
	rig.world.building[2] = 3;
	rig.world.queues[2] = {Order(CommandKind::Build, 9, 140)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist && rig.Own(1).target == 3);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], NO_UNIT);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	KT1_CHECK_EQ(rig.world.queues[1].back().tag, 7u);
	const auto tag = rig.Own(1).tag;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.Own(1).tag, tag);
	rig.world.units[3].beingBuilt = false;
	rig.world.units[3].build = 1;
	rig.world.building.erase(2);
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	KT1_CHECK_EQ(rig.state.guardRepair[slot], 2);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
}

KT1_RATE_CASE("ORD-ACT-GUARD-REPAIR-NEAR", "BP3a: a guard of a unit leaves damaged and unfinished allies near its charge alone, and mends the charge itself") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.Put(3, DEF_TANK, 0, 200, 100, 50);    // damaged, within guard.half (120) of the charge
	rig.Put(4, DEF_TANK, 0, 160, 100, 50);    // unfinished, nearer
	rig.world.units[4].beingBuilt = true;
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	// PARITY:faf-re CUnitGuardTask.cpp:1377-1436; the search around (:1438-1524) is a spot guard's
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], NO_UNIT);
	KT1_CHECK(rig.Own(1).kind != OwnKind::Repair);
	rig.world.units[2].health = 50;           // the opposite case: the charge itself is damaged (:1387-1389)
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.guardRepair[rig.state.SlotOf(1)], 2);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
}

KT1_RATE_CASE("ORD-ACT-GUARD-DRIVING", "BP3a: a damaged charge is mended while it stands; under way its guard follows, and lets a mending go") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100, 50);
	rig.world.units[2].vx = 2;
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind != OwnKind::Repair);
	rig.world.units[2].vx = 0;                // the opposite case
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Repair && rig.Own(1).target == 2);
	rig.world.units[2].vx = 2;                // it drives on
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind != OwnKind::Repair);
	for (const OrderView& c: rig.world.queues[1]) KT1_CHECK(c.kind != CommandKind::Repair);
	rig.world.queues[1] = {Order(CommandKind::Repair, 9, 2, true), Order(CommandKind::Guard, 7, 2)};   // the engine's own
	rig.state.own[rig.state.SlotOf(1)] = OwnStep{};
	CheckGuard(a, 1, 2, 7);
	for (const OrderView& c: rig.world.queues[1]) KT1_CHECK(c.kind != CommandKind::Repair);
}

KT1_RATE_CASE("ORD-ACT-GUARD-REFUEL", "DS-000167: a repairing guard serves its landed aircraft while the tank is short") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.world.units[2].fuelShort = true;
	rig.world.units[2].airborne = true;
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind != OwnKind::Repair);
	rig.world.units[2].airborne = false;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 2"));
}

KT1_RATE_CASE("ORD-ACT-FERRY-SPOT", "MO11: a rider waits where its beacon was when it set out; ordered anew it walks to where it is (PARITY: faf-re CUnitWaitForFerryTask.cpp:209-228)") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_FACTORY, 0, 900, 100);   // the beacon, dragged here
	rig.Put(3, DEF_TANK, 0, 900, 300);
	FerryRoute& route = rig.state.ferry[rig.state.SlotOf(3)];
	route.active = true;
	route.marker = 2;
	rig.state.ferryUnits.Insert(3);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.state.ferrySpots = {{1, 2, 100, 0, 100}};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.log.empty());
	rig.state.ferrySpots.clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
}

KT1_RATE_CASE("ORD-ACT-GUARD-FOLLOWER", "DS-000168: an engineer's guard with nothing to do ends when an order waits behind it") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 900, 100);
	rig.Put(3, DEF_TANK, 0, 100, 140);
	rig.Put(4, DEF_TANK, 0, 1500, 100, 40);
	const OrderView guard = Order(CommandKind::Guard, 7, 2), move = Order(CommandKind::Move, 8, 500);
	Actor a = rig.At(0);
	rig.world.queues[1] = {guard};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);       // nothing behind it: it follows on
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	rig.world.queues[1].push_back(move);
	rig.world.queues[2] = {Order(CommandKind::Repair, 9, 4)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Assist);       // work first
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(3));
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
	KT1_CHECK_EQ(rig.world.queues[1][0].tag, 8u);        // its follow or assist step and the guard are gone
	KT1_CHECK(rig.Own(1).kind == OwnKind::None);
	rig.world.queues[3] = {guard, move};
	CheckGuard(a, 3, 2, 7);
	KT1_CHECK(rig.world.queues[3].size() >= 2);          // not an engineer: it keeps the guard
}

// PARITY:faf-re CUnitGuardTask.cpp:505-517, 1140-1146
KT1_RATE_CASE("ORD-ACT-GUARD-SITE-DONE", "an engineer's guard of an upgrading structure ends with the upgrade; one of a finished structure stays") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 130, 100);
	Actor a = rig.At(0);
	const auto kept = [&rig](uint32_t tag) {
		for (const OrderView& o : rig.world.queues[1])
			if (o.tag == tag) return true;
		return false;
	};
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.upgrading = 2;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(kept(7));                                  // the upgrade runs
	rig.world.upgrading = NO_UNIT;
	rig.world.queues[2] = {Order(CommandKind::Move, 5, 500)};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(kept(7));                                  // it has an order of its own left
	rig.world.queues[2].clear();
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(rig.world.queues[1].empty());              // the engineer is idle
	rig.world.queues[1] = {Order(CommandKind::Guard, 9, 2)};
	CheckGuard(a, 1, 2, 9);
	CheckGuard(a, 1, 2, 9);
	KT1_CHECK(kept(9));                                  // given on the finished structure: it stays
	rig.world.upgrading = 2;
	CheckGuard(a, 1, 2, 9);
	rig.world.upgrading = NO_UNIT;
	CheckGuard(a, 1, 2, 9);
	KT1_CHECK(kept(9));                                  // and helps a later upgrade without leaving
}

KT1_RATE_CASE("ORD-ACT-GUARD-SHIELD", "full health and room in the shield: the guard tops it up") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 120, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.shield = true;
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.guardShield[rig.state.SlotOf(1)], 2);
	KT1_CHECK_EQ(rig.state.shieldUnits.Size(), 1);
	rig.world.shield = false;
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.state.shieldUnits.Size(), 0);
	KT1_CHECK(rig.world.log.empty());   // at rest and near: no follow
}

KT1_RATE_CASE("ORD-ACT-FOLLOW", "a guard far from its unit follows, and replaces its own earlier step") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 900, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 100"));
	KT1_CHECK_EQ(rig.Own(1).tag, 101u);
}

KT1_RATE_CASE("ORD-ACT-ASSIST", "a guard of a builder takes its work through a chain, and drops it when the work changes") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.Put(3, DEF_BUILDER, 0, 140, 100);
	rig.Put(4, DEF_TANK, 0, 160, 100, 40);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 3)};
	rig.world.queues[3] = {Order(CommandKind::Repair, 9, 4)};
	Actor a = rig.At(0);
	const Task task = GuardTask(a, 1);
	KT1_CHECK(task.kind == WorkKind::Repair);
	KT1_CHECK_EQ(task.target, 4);
	KT1_CHECK_EQ(task.lead, 3);
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 repair 4"));
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));   // the step it has is the one wanted
	rig.world.queues[3].clear();
	KT1_CHECK(!CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("remove 1 100"));
	KT1_CHECK(rig.Own(1).kind == OwnKind::None);
}

KT1_RATE_CASE("ORD-ACT-ASSIST-MAKER", "a unit with a build rate but no repair in its order list only follows the builder it guards; with it, it helps") {
	for (const bool repairs: {false, true}) {
		Rig rig(testCase.StepsPerSecond());
		DefFacts& maker = rig.state.defs[DEF_BUILDER];
		maker.Set(DefFlag::HasSpecAccepts, true);
		maker.specAccepts = BitOf(AcceptWord::Guard) | (repairs ? BitOf(AcceptWord::Repair) : 0u);
		rig.Put(1, DEF_BUILDER, 0, 100, 100);
		rig.Put(2, DEF_BUILDER, 0, 120, 100);
		rig.Put(4, DEF_TANK, 0, 160, 100, 40);
		rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
		rig.world.queues[2] = {Order(CommandKind::Repair, 9, 4)};
		Actor a = rig.At(0);
		KT1_CHECK_EQ(CheckAssist(a, 1, 2), repairs);
		KT1_CHECK_EQ(rig.world.log.size(), size_t(repairs ? 1 : 0));
	}
}

// playtest bug 14; PARITY:faf-re CUnitGuardTask.cpp:1404-1433, 1370-1374
KT1_RATE_CASE("ORD-ACT-ASSIST-SILO", "a guard of a builder that helps with a missile helps with it too, until it is made") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.Put(4, DEF_TANK, 0, 160, 100);   // it makes missiles
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 4)};
	Actor a = rig.At(0);
	KT1_CHECK(!CheckAssist(a, 1, 2));
	rig.world.enhancing = 4;
	KT1_CHECK(!CheckAssist(a, 2, 4));   // its own guard order is the help
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 guard 4"));
	KT1_CHECK(CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.world.enhancing = NO_UNIT;
	KT1_CHECK(!CheckAssist(a, 1, 2));
	KT1_CHECK_EQ(rig.world.log.back(), std::string("remove 1 100"));
	DefFacts sub;   // a missile submarine: a builder that takes no repair order
	sub.Set(DefFlag::Assists, true);
	KT1_CHECK(HelpsCharge(sub));
	sub.Set(DefFlag::HasSpecAccepts, true);
	sub.specAccepts = BitOf(AcceptWord::Guard);
	KT1_CHECK(!HelpsCharge(sub));
	sub.specAccepts |= BitOf(AcceptWord::Repair);
	KT1_CHECK(HelpsCharge(sub));
}

KT1_RATE_CASE("ORD-ACT-GUARD-TRANSFER", "11-075 a command chain ends when its leader changes sides") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.Put(3, DEF_FACTORY, 1, 140, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 3)};
	Actor a = rig.At(0);
	KT1_CHECK(GuardTask(a, 1).kind == WorkKind::None);
	CheckGuard(a, 2, 3, 8);
	KT1_CHECK(rig.world.queues[2].empty());
}

KT1_RATE_CASE("ORD-ACT-ASSIST-LOOP", "guards that guard each other have no work") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_BUILDER, 0, 100, 100);
	rig.Put(2, DEF_BUILDER, 0, 120, 100);
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.world.queues[2] = {Order(CommandKind::Guard, 8, 1)};
	Actor a = rig.At(0);
	const Task task = GuardTask(a, 1);
	KT1_CHECK(task.kind == WorkKind::None);
	KT1_CHECK_EQ(task.lead, 2);
}

KT1_RATE_CASE("ORD-ACT-GUARD-ROUND-ITSELF", "OR2a: a guard takes an enemy near itself and within its weapons' reach, not one near its charge") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_TANK].guardScan = 152;   // 19 map units
	rig.state.defs[DEF_TANK].reach = 144;       // 18
	rig.Put(1, DEF_TANK, 0, 1000, 1000);
	rig.Put(2, DEF_TANK, 0, 1070, 1000);        // 9 off: the guard is in place
	rig.Put(4, DEF_TANK, 1, 1176, 1000);        // 22 from the guard, 13 from the charge
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	const auto attacks = [&] { return std::count(rig.world.log.begin(), rig.world.log.end(), std::string("insert 1 attack 4")); };
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(attacks(), 0);
	rig.world.units[4].x = 1148;                // 18.5: inside the scan radius, past the reach
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(attacks(), 0);
	rig.world.units[4].x = 880;                 // 15 from the guard, 24 from the charge
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	rig.state.own[rig.state.SlotOf(1)] = {};
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(attacks(), 1);
}

KT1_RATE_CASE("ORD-ACT-GUARD-ESCORT", "a pointer-only guard does not attack an enemy near the guarded unit: it follows; when the guarded unit dies the guard order goes (the halt is on again)") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_ESCORT, 0, 100, 100);
	rig.Put(2, DEF_TANK, 0, 900, 100);
	rig.Put(3, DEF_TANK, 1, 950, 100);   // an armed enemy within guard.half (120) of the guarded unit
	rig.world.queues[1] = {Order(CommandKind::Guard, 7, 2)};
	Actor a = rig.At(0);
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK(!rig.state.defs[DEF_ESCORT].Armed());
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK(rig.world.log[0].find("insert 1 move ") == 0);   // Follow, no attack insert
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	rig.world.units[2].dead = true;    // R6: the own step and the guard order are removed
	CheckGuard(a, 1, 2, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(3));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 100"));
	KT1_CHECK_EQ(rig.world.log[2], std::string("remove 1 7"));
	KT1_CHECK(rig.world.queues[1].empty());
	// the halt is derived state (PointerOnly with a halt radius): with the guard off it is on again for an attack-move
	KT1_CHECK(rig.state.defs[DEF_ESCORT].Has(DefFlag::PointerOnly) && rig.state.defs[DEF_ESCORT].escortHalt > 0);
}

KT1_RATE_CASE("ORD-ACT-REACH", "a builder held out of reach walks round to a spot, and the walk ends in reach") {
	const int steps = testCase.StepsPerSecond();
	Rig rig(steps);
	rig.Put(1, DEF_BUILDER, 0, 100, 500);
	rig.Put(2, DEF_TANK, 0, 500, 500, 40);
	rig.world.queues[1] = {Order(CommandKind::Repair, 7, 2)};
	Actor start = rig.At(0);
	CheckReach(start, 1, CommandKind::Repair, 2);
	KT1_CHECK(rig.world.log.empty());   // the first look only records
	Actor later = rig.At(steps);        // one second without getting closer
	CheckReach(later, 1, CommandKind::Repair, 2);
	const size_t slot = rig.state.SlotOf(1);
	const ReachWalk walk = rig.state.walk[slot];
	KT1_CHECK(walk.active);
	KT1_CHECK_EQ(static_cast<size_t>(walk.count), rig.world.log.size());
	KT1_CHECK(walk.count >= 2);
	Actor during = rig.At(steps + 3);
	CheckWalk(during, 1);
	KT1_CHECK(rig.state.walk[slot].active);
	rig.world.units[1].x = 460;
	CheckWalk(during, 1);
	KT1_CHECK(!rig.state.walk[slot].active);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
}

KT1_RATE_CASE("ORD-ACT-REACH-GIVES-UP", "the player's repair, reclaim or capture of something out of reach for good ends after a clear try, and the order behind it is next") {
	const int steps = testCase.StepsPerSecond();
	enum class How { Stuck, Walks, Internal, Held, Drives, Works, Jam, Later, Patrol };
	// seconds until the order is gone; -1: it still stands after three minutes
	const auto run = [&](CommandKind kind, How how) {
		Rig rig(steps);
		rig.Put(1, DEF_BUILDER, 0, 100, 500);
		rig.Put(2, DEF_TANK, kind == CommandKind::Repair ? 0 : 1, 500, 500, 40);
		rig.world.units[1].held = how == How::Held;
		if (how == How::Works) rig.world.capturing[1] = 2;
		rig.world.way = how == How::Jam ? WayIn::Open : WayIn::Shut;
		rig.world.laterLooks = how == How::Later ? 4 : 0;
		auto behind = Order(CommandKind::Move, 8, 900);
		rig.world.queues[1] = {Order(kind, 7, 2, how == How::Internal), behind};
		if (how == How::Patrol) {
			OrderView there = Order(CommandKind::Patrol, 8, 900), back = Order(CommandKind::Patrol, 9, 100);
			there.numParams = back.numParams = 3;
			rig.world.queues[1] = {Order(kind, 7, 2), there, back};
		}
		for (int half = 0; half <= 360; ++half) {
			Actor a = rig.At(half * steps / 2);
			const auto slot = rig.state.SlotOf(1);
			if (how == How::Drives) rig.world.units[1].z += 20;   // a long way round: no nearer, but under way
			if (rig.state.walk[slot].active) {                    // the walks lead nowhere, whether it gets along on them or not
				if (how == How::Walks) rig.world.units[1].z = (half % 8 < 4) ? 500.0f : 560.0f;
				CheckWalk(a, 1);
			} else {
				CheckReach(a, 1, kind, 2);
			}
			const auto& q = rig.world.queues[1];
			if (std::none_of(q.begin(), q.end(), [](const OrderView& o) { return o.tag == 7; })) {
				KT1_CHECK(q.size() == (how == How::Patrol ? 2u : 1u) && q[0].tag == 8);
				return half / 2;
			}
		}
		return -1;
	};
	for (const CommandKind kind: {CommandKind::Repair, CommandKind::Reclaim, CommandKind::Capture})
		KT1_CHECK_EQ(run(kind, How::Stuck), 8);
	KT1_CHECK(run(CommandKind::Repair, How::Walks) > 20);        // it gets every try round the target
	KT1_CHECK_EQ(run(CommandKind::Repair, How::Internal), -1);   // a guard's own step is the guard's to end
	KT1_CHECK_EQ(run(CommandKind::Capture, How::Held), -1);
	KT1_CHECK_EQ(run(CommandKind::Capture, How::Drives), -1);
	KT1_CHECK_EQ(run(CommandKind::Capture, How::Works), -1);
	for (const CommandKind kind: {CommandKind::Repair, CommandKind::Reclaim, CommandKind::Capture})
		KT1_CHECK_EQ(run(kind, How::Jam), -1);               // a way leads there, others stand in it: it waits its turn
	KT1_CHECK_EQ(run(CommandKind::Capture, How::Later), 10);     // put off four checks of half a second
	KT1_CHECK_EQ(run(CommandKind::Capture, How::Patrol), 8);     // Shift patrol points behind it
}

KT1_RATE_CASE("ORD-ACT-WORK", "the attack-move starts before the reach work; the strip removes and notes the step") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	TurnUnit unit;
	unit.unit = 1;
	unit.defId = DEF_TANK;
	std::vector<OrderView> q = {Order(CommandKind::Repair, 5, 2, true), Order(CommandKind::Fight, 7, 0)};
	SetTurnQueue(unit, q);
	rig.world.queues[1] = q;
	TurnWork work;
	work.unit = 1;
	work.startAMove = true;
	work.stripBelow = 1;
	Actor a = rig.At(12);
	RunTurnWork(a, unit, work);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	KT1_CHECK_EQ(rig.world.log[0], std::string("amove 1 5"));
	KT1_CHECK_EQ(rig.world.log[1], std::string("remove 1 5"));
	KT1_CHECK_EQ(rig.state.stripped[rig.state.SlotOf(1)], 12);
}

KT1_RATE_CASE("ORD-ACT-PATROL-ONE-ATTACK", "IN2: a patrolling unit has one attack: the engine's own pick is taken over, or gives way to a better one") {
	const auto check = [&](Rig& rig, int32_t laneOfFar) {
		rig.Put(1, DEF_TANK, 0, 100, 100);
		rig.Put(4, DEF_TANK, 1, 200, 100);
		rig.Put(5, DEF_TANK, 1, 220, 100);
		rig.world.lanes[4] = 3;
		rig.world.lanes[5] = laneOfFar;
		rig.world.queues[1] = {Order(CommandKind::Attack, 9, 4, true), Order(CommandKind::Patrol, 7, 0)};
		Actor a = rig.At(0);
		CheckPatrol(a, 1);
	};
	Rig same(testCase.StepsPerSecond());
	check(same, 3);
	KT1_CHECK(same.world.log.empty());
	KT1_CHECK(same.Own(1).kind == OwnKind::Attack && same.Own(1).tag == 9 && same.Own(1).target == 4);
	Rig better(testCase.StepsPerSecond());
	check(better, 1);
	KT1_CHECK_EQ(better.world.log.size(), size_t(2));
	KT1_CHECK(better.world.log.front() == "remove 1 9" && better.world.log.back() == "insert 1 attack 5");
	KT1_CHECK_EQ(std::count_if(better.world.queues[1].begin(), better.world.queues[1].end(), [](const OrderView& o) { return o.kind == CommandKind::Attack; }), 1);
}

KT1_RATE_CASE("ORD-DS51-PATROL-PRIORITY", "DS-000051: patrol and guard engage by the weapon's target-priority lane, then the nearest") {
	// pure: the lower lane wins at any distance; within a lane the nearest; a lane < 0 is never taken
	BestEnemy b;
	b.Offer(4, 3, 100, true);
	b.Offer(5, 1, 400, true);
	b.Offer(6, -1, 1, true);
	KT1_CHECK_EQ(b.id, 5);
	BestEnemy tie;
	tie.Offer(7, 1, 50, false);
	tie.Offer(6, 1, 50, false);
	KT1_CHECK_EQ(tie.id, 7);   // guard: the first offered keeps a tie
	tie.Offer(6, 1, 50, true);
	KT1_CHECK_EQ(tie.id, 6);   // patrol: the lower id
	// patrol: the nearer mex (lane 3) loses to the farther engineer (lane 1), as the original's FindBestEnemy
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.Put(4, DEF_TANK, 1, 200, 100);
	rig.Put(5, DEF_TANK, 1, 220, 100);
	rig.world.lanes[4] = 3;
	rig.world.lanes[5] = 1;
	rig.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor a = rig.At(0);
	CheckPatrol(a, 1);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 1 attack 5"));
	// control: equal lanes keep the nearest
	Rig same(testCase.StepsPerSecond());
	same.Put(1, DEF_TANK, 0, 100, 100);
	same.Put(4, DEF_TANK, 1, 200, 100);
	same.Put(5, DEF_TANK, 1, 220, 100);
	same.world.queues[1] = {Order(CommandKind::Patrol, 7, 0)};
	Actor s = same.At(0);
	CheckPatrol(s, 1);
	KT1_CHECK_EQ(same.world.log[0], std::string("insert 1 attack 4"));
}

// a guard of the spot (x, z)
static OrderView SpotGuard(uint32_t tag, float x, float z) {
	OrderView v = Order(CommandKind::GuardGround, tag, x);
	v.numParams = 3;
	v.params[2] = z;
	return v;
}

KT1_CASE("ORD-SPOT-TURN", "a guard of a spot has a turn of its own, also behind its own step, and never leaves the turn as a plain order") {
	Rate::SetStepsPerSecond(30);
	State state;
	OrdersConfig config;
	state.Init(MAX_UNITS, DEF_BUILDER, 4096, 4096, config);
	const TurnParams params = MakeTurnParams(config);
	for (const bool step: {false, true}) {
		TurnUnit unit;
		unit.unit = 1;
		unit.defId = DEF_TANK;
		std::vector<OrderView> queue = {SpotGuard(7, 600, 300)};
		if (step) queue.insert(queue.begin(), Order(CommandKind::Attack, 9, 5, true));
		SetTurnQueue(unit, queue);
		unit.queueLen = static_cast<int32_t>(queue.size());
		const TurnWork work = VisitUnit(state, params, 100 + (step ? 50 : 0), unit);
		KT1_CHECK(work.guard == GuardAction::Spot && !work.plain && work.Acts());
		KT1_CHECK_EQ(work.orderTag, 7u);
		KT1_CHECK_EQ(work.spotX, 600.0f);
		KT1_CHECK_EQ(work.spotZ, 300.0f);
	}
}

KT1_RATE_CASE("ORD-SPOT-PLACE", "a guard of a spot walks to its place once, stays where the walk ended, and goes back when pushed off (CUnitGuardTask.cpp:1019-1115)") {
	Rig rig(testCase.StepsPerSecond());
	rig.Put(1, DEF_TANK, 0, 100, 100);
	rig.world.queues[1] = {SpotGuard(7, 600, 100)};
	Actor a = rig.At(0);
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	KT1_CHECK_EQ(rig.world.log[0], std::string("insert 1 move 600"));
	CheckGuardSpot(a, 1, 600, 100, 7);                         // on its way
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.world.queues[1].erase(rig.world.queues[1].begin());    // the walk ended, short of a taken place
	rig.world.units[1].x = 540;
	for (int i = 0; i < 3; ++i) CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.world.units[1].x = 440;                                // pushed off
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(2));
	KT1_CHECK_EQ(rig.world.log[1], std::string("insert 1 move 600"));
	KT1_CHECK_EQ(rig.world.queues[1].back().tag, 7u);          // the order stays
}

KT1_RATE_CASE("ORD-SPOT-ENEMY", "a guard of a spot takes an enemy in its scan radius, lets it go past its leash, and comes back within half the radius before the next (CUnitGuardTask.cpp:1779-1816, CAcquireTargetTask.cpp:231-256)") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_TANK].guardScan = 200;
	rig.state.defs[DEF_TANK].guardReturn = 300;
	rig.Put(1, DEF_TANK, 0, 600, 100);
	rig.Put(5, DEF_TANK, 1, 750, 100);
	rig.world.queues[1] = {SpotGuard(7, 600, 100)};
	Actor a = rig.At(0);
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 attack 5"));
	rig.world.units[1].x = 880;                                // inside the leash: it goes on
	rig.world.units[5].x = 1000;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
	rig.world.units[1].x = 920;                                // past it: back to the spot, the enemy still near
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 move 600"));
	rig.world.units[1].x = 800;                                // inside the leash, not yet within half the radius
	rig.world.units[5].x = 850;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Follow);
	rig.world.units[1].x = 690;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK(rig.Own(1).kind == OwnKind::Attack);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));       // the walk is gone
	rig.world.units[1].x = 600;                                // on hold fire it takes none
	rig.world.units[1].holdsFire = true;
	rig.world.queues[1] = {SpotGuard(8, 600, 100)};
	rig.world.log.clear();
	CheckGuardSpot(a, 1, 600, 100, 8);
	KT1_CHECK(rig.world.log.empty());
}

KT1_RATE_CASE("ORD-SPOT-REPAIR", "a builder guarding a spot repairs and finishes the nearest standing ally round the spot, and helps what one works on (CUnitGuardTask.cpp:1438-1524)") {
	const auto pick = [&](auto change) {
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_BUILDER].guardScan = 200;
		rig.Put(1, DEF_BUILDER, 0, 600, 100);
		rig.world.queues[1] = {SpotGuard(7, 600, 100)};
		change(rig);
		Actor a = rig.At(0);
		CheckGuardSpot(a, 1, 600, 100, 7);
		return rig.world.log.empty() ? std::string() : rig.world.log.back();
	};
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100, 50); r.Put(3, DEF_TANK, 0, 660, 100, 50); }), std::string("insert 1 repair 3"));
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100); r.world.units[2].beingBuilt = true; }), std::string("insert 1 repair 2"));
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100); }), std::string());                 // whole
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 850, 100, 50); }), std::string());             // outside the radius
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 1, 700, 100, 50); }), std::string());             // an enemy
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100, 50); r.world.units[2].vx = 1; }), std::string());         // under way
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100, 50); r.world.units[2].airborne = true; }), std::string());
	// a builder in the radius: its site, though that lies outside
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_BUILDER, 0, 780, 100); r.Put(4, DEF_FACTORY, 0, 850, 100); r.world.units[4].beingBuilt = true; r.world.building[2] = 4; }),
		std::string("insert 1 repair 4"));
	KT1_CHECK_EQ(pick([](Rig& r) { r.Put(2, DEF_TANK, 0, 700, 100); r.world.enhancing = 2; }), std::string("insert 1 guard 2"));
	KT1_CHECK_EQ(pick([](Rig& r) { r.state.defs[DEF_BUILDER].Set(DefFlag::Repairs, false); r.Put(2, DEF_TANK, 0, 700, 100, 50); }), std::string());
}

KT1_RATE_CASE("ORD-SPOT-STEPS", "its repair goes on until the target moves off, its help until the upgrade is done; then the guard goes on") {
	Rig rig(testCase.StepsPerSecond());
	rig.state.defs[DEF_BUILDER].guardScan = 200;
	rig.Put(1, DEF_BUILDER, 0, 600, 100);
	rig.Put(2, DEF_TANK, 0, 700, 100, 50);
	rig.world.queues[1] = {SpotGuard(7, 600, 100)};
	Actor a = rig.At(0);
	CheckGuardSpot(a, 1, 600, 100, 7);
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.log.size(), size_t(1));
	rig.world.units[2].vx = 1;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
	rig.world.units[2].vx = 0;
	rig.world.units[2].health = 100;
	rig.world.enhancing = 2;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.log.back(), std::string("insert 1 guard 2"));
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(2));
	rig.world.enhancing = NO_UNIT;
	CheckGuardSpot(a, 1, 600, 100, 7);
	KT1_CHECK_EQ(rig.world.queues[1].size(), size_t(1));
	KT1_CHECK_EQ(rig.world.queues[1][0].tag, 7u);
}

KT1_RATE_CASE("ORD-SPOT-NEXT", "an engineer with nothing to do at the spot goes on to its next order; a tank stays (CUnitGuardTask.cpp:1127-1138)") {
	for (const int32_t def: {DEF_BUILDER, DEF_TANK}) {
		Rig rig(testCase.StepsPerSecond());
		rig.state.defs[DEF_BUILDER].Set(DefFlag::Engineer, true);
		rig.Put(1, def, 0, 600, 100);
		rig.world.queues[1] = {SpotGuard(7, 600, 100), Order(CommandKind::Move, 8, 900)};
		Actor a = rig.At(0);
		CheckGuardSpot(a, 1, 600, 100, 7);
		KT1_CHECK_EQ(rig.world.queues[1].front().tag, def == DEF_BUILDER ? 8u : 7u);
	}
}
