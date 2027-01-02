/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/AMove: the walk, the tick, the pick and the builder step (AMoveStep.h), at 30 and at 10 steps per second where
// time matters. The expected behaviour is ord_orders.lua's.

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <vector>

#include "../KT1Test.h"

#include "AMoveFake.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"

using namespace AMoveTest;
using KT1::Core::Rate;

KT1_RATE_CASE("AM-PHASE", "the first upkeep is at once, then each unit keeps its own phase within the tick") {
	Run run;
	const Ord::Step tick = Rate::Every(0.2);
	KT1_CHECK_EQ(run.params.tick, tick);
	uint8_t flags = 0;
	KT1_CHECK_EQ(NextUpkeep(flags, 13, 100, tick), 100 + 1 + 13 % tick);
	KT1_CHECK_EQ(NextUpkeep(flags, 13, 200, tick), 200 + tick);
	KT1_CHECK_EQ(NextPick(flags, 13, 200, tick), 200 + 1 + 13 % tick);
}

KT1_RATE_CASE("AM-START", "a start drives to the goal, shows route mode and notes a ground unit for the group cap") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.Start(1, 1000, 0);
	KT1_CHECK_EQ(run.world.Take(), std::string("drive 1 1000,0"));
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
	KT1_CHECK(run.state.Running(1, TAG));
	KT1_CHECK_EQ(run.state.started.size(), size_t(1));
}

KT1_RATE_CASE("AM-ARRIVE", "at the goal the task ends and removes its order") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.Start(1, 1000, 0);
	run.Steps(run.params.tick * 2);
	run.world.Take();
	run.world.At(1).x = 995;
	std::string events;
	for (int i = 0; i < run.params.tick && events.find("arrived") == std::string::npos; ++i) {
		run.Step();
		events = run.Events();
	}
	KT1_CHECK(events.find("1:arrived") != std::string::npos);
	KT1_CHECK_EQ(run.world.Take(), std::string("remove 1 tag7"));
	KT1_CHECK(run.state.SlotOf(1) == KT1::Core::DenseIndex::NONE);
}

KT1_RATE_CASE("AM-FORMATION-WAIT", "FRM-006 R10: a unit at the goal keeps its order until its formation is together") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.Start(1, 1000, 0);
	run.Steps(run.params.tick * 2);
	run.world.At(1).x = 995;
	run.world.waits = true;
	run.world.Take();
	run.Steps(run.params.tick * 2);
	KT1_CHECK(run.world.Take().find("remove") == std::string::npos && run.state.SlotOf(1) != KT1::Core::DenseIndex::NONE);
	run.world.waits = false;
	run.Steps(run.params.tick);
	KT1_CHECK(run.world.Take().find("remove 1 tag7") != std::string::npos && run.state.SlotOf(1) == KT1::Core::DenseIndex::NONE);
}

KT1_RATE_CASE("AM-NEAR-GOAL", "near the goal without headway for two seconds counts as arrived") {
	Run run;
	run.world.Add(1, 980, 0, Soldier());   // 20 elmos out: past the arrival radius, within four of it
	run.Start(1, 1000, 0);
	int steps = 0;
	while (run.state.SlotOf(1) != KT1::Core::DenseIndex::NONE && steps < 10 * run.params.tick + 200) {
		run.Step();
		++steps;
	}
	const int stall = 2 * testCase.StepsPerSecond();
	KT1_CHECK_MSG(steps >= stall && steps <= stall + 2 * run.params.tick + 1, "arrived after the stall");
}

KT1_RATE_CASE("AM-HELD-NEAR-GOAL", "a unit its script holds near the goal keeps its order and drives the rest once let go") {
	const int sps = testCase.StepsPerSecond();
	for (const float holdS : {3.5f, 10.0f}) {
		Run run;
		run.world.Add(1, 970, 0, Soldier());   // 30 elmos out: near enough for the two-second stall to count as arrived
		run.Start(1, 1000, 0);
		run.world.At(1).held = true;
		run.Steps(static_cast<int>(holdS * static_cast<float>(sps)));
		KT1_CHECK(run.state.SlotOf(1) != KT1::Core::DenseIndex::NONE);
		run.world.At(1).held = false;
		for (int i = 0; i < 4 * sps && run.state.SlotOf(1) != KT1::Core::DenseIndex::NONE; ++i) {
			run.world.At(1).x = std::min(1000.0f, run.world.At(1).x + 30.0f / static_cast<float>(sps));
			run.Step();
		}
		KT1_CHECK(run.state.SlotOf(1) == KT1::Core::DenseIndex::NONE);              // done, the next order runs
		KT1_CHECK(1000 - run.world.At(1).x <= run.params.arrive);                    // and not before it was there
	}
}

KT1_RATE_CASE("AM-FRONT-LOST", "a replaced front order ends the task at the unit's next tick, not before") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.Start(1, 1000, 0);
	run.Step();                                  // the first tick; the next one is a phase of the tick away
	run.world.At(1).front = {false, 8};
	run.world.Take();
	const KT1::Core::DenseIndex::Slot slot = run.state.SlotOf(1);
	const Ord::Step wait = std::min(run.state.due[slot], run.state.pickDue[slot]) - run.now;
	KT1_CHECK(wait > 1);                         // the next tick is not the next step
	int steps = 0;
	while (run.state.SlotOf(1) != KT1::Core::DenseIndex::NONE && steps < 20) {
		run.Step();
		++steps;
	}
	KT1_CHECK_EQ(steps, static_cast<int>(wait));
	KT1_CHECK_EQ(run.Events(), std::string("1:front_lost"));
	KT1_CHECK_EQ(run.world.Take(), std::string(""));
}

KT1_RATE_CASE("AM-FIGHT", "with no leash set: a threat near the route is closed with, held at reach, and left when it leaves the strip") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 100, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 300,100 r90"));
	KT1_CHECK(run.world.shown[1].first == Mode::Fight && run.world.shown[1].second == 2);
	KT1_CHECK_EQ(run.state.AttackersOf(2).size(), size_t(1));
	KT1_CHECK_EQ(run.state.FightTarget(1), 2);    // what a gunship circles (ORD-003 v3 R12)
	const uint32_t tag = run.state.tag[run.state.SlotOf(1)];
	KT1_CHECK_EQ(run.state.HeldOn(1, tag), Ord::NO_UNIT);   // still closing: its hull is the drive's
	run.world.At(1).x = 250;                      // within reach: stop there, once
	run.world.At(1).z = 60;
	run.Steps(3 * run.params.tick);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 250,60 r1"));
	KT1_CHECK_EQ(run.state.HeldOn(1, tag), 2);
	KT1_CHECK_EQ(run.state.HeldOn(1, tag + 1), Ord::NO_UNIT);
	run.world.At(2).z = 400;                      // out of the strip (150): back to where it left the route
	run.Steps(run.params.tick);
	const std::string log = run.world.Take();
	KT1_CHECK_MSG(log.find("goal 1 0,0 r7.68") == 0, "the way back first");
	KT1_CHECK(run.ModeOf(1) == Mode::Back);
	KT1_CHECK_EQ(run.state.FightTarget(1), Ord::NO_UNIT);
	KT1_CHECK_EQ(run.state.HeldOn(1, tag), Ord::NO_UNIT);
	run.world.At(1).x = 3;
	run.world.At(1).z = 0;
	run.Steps(2 * run.params.tick);
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
	KT1_CHECK(run.world.Take().find("drive 1 1000,0") != std::string::npos);
}

KT1_RATE_CASE("AM-CHASE-AGAIN", "PARITY:CUnitAttackTargetTask.cpp:1272-1294: under way to its target a unit is sent again only past 10 map units, or once it stops") {
	Run run;
	run.world.Add(1, 0, 0, Soldier()).driving = true;
	run.world.Add(2, 300, 0, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 300,0 r90"));
	run.world.At(2).x = 379;                      // 79 elmos: no new goal, however many ticks pass
	run.Steps(4 * run.params.tick);
	KT1_CHECK_EQ(run.world.Take(), std::string());
	run.world.At(2).x = 381;
	run.Steps(3 * run.params.tick);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 381,0 r90"));
	run.world.At(2).y = 81;                       // a climb counts
	run.Steps(3 * run.params.tick);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 381,0 r90"));
	run.world.At(1).driving = false;              // at rest short of it: sent again at its next look
	run.Step();
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 381,0 r90"));
}

KT1_RATE_CASE("AM-TARGET-DIED", "the units on a dead target look again on the next step") {
	Run run(1000);                                // picks far apart
	constexpr UnitId U = 50;                      // its pick phase is 50 steps on
	run.world.Add(U, 0, 0, Soldier());
	run.world.Add(2, 300, 0, Soldier(), 1);
	run.Start(U, 1000, 0);
	run.Steps(3);
	KT1_CHECK_EQ(run.TargetOf(U), 2);
	KT1_CHECK(run.state.pickDue[run.state.SlotOf(U)] > run.now + 10);
	run.world.At(2).alive = false;
	Walker w = run.W();
	UnitDestroyed(w, 2);
	run.world.bodies.erase(2);
	run.Step();
	KT1_CHECK(run.Events().find("50:pick_due") != std::string::npos);     // only the death brings the pick forward
	KT1_CHECK(run.ModeOf(U) == Mode::Route);
	KT1_CHECK_EQ(run.TargetOf(U), Ord::NO_UNIT);
}

KT1_RATE_CASE("AM-PICK-ORDER", "weapon 1's targets first, then rank, then distance, then the lower id") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 100, 0, Soldier(), 1).primary = false;   // nearest, but only another weapon takes it
	run.world.Add(3, 400, 0, Soldier(), 1).rank = 1;
	run.world.Add(4, 500, 0, Soldier(), 1);
	run.world.Add(5, 500, 0, Soldier(), 1);
	run.Start(1, 1000, 0);
	Walker w = run.W();
	Choice c = PickEnemy(w, 1, 0, 0);
	KT1_CHECK_EQ(c.target, 4);
	KT1_CHECK(c.primary);
	for (const int id : {3, 4, 5}) run.world.At(id).alive = false;
	++w.now;
	c = PickEnemy(w, 1, 0, 0);
	KT1_CHECK_EQ(c.target, 2);
	KT1_CHECK(!c.primary);
}

KT1_RATE_CASE("AM-NO-RUSH", "DS-000268: an attack-move passes over a threat outside the no-rush circle and takes it when the time is over") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 100, Soldier(), 1);
	run.world.area = {0, 0, 310};             // the threat is 316 from its centre
	run.Start(1, 1000, 0);
	run.Steps(3 * run.params.tick);
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
	run.world.area = {};
	run.Steps(3 * run.params.tick);
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	KT1_CHECK_EQ(run.TargetOf(1), 2);
}

KT1_RATE_CASE("AM-PICK-UNARMED", "OR1c PARITY:CAiAttackerImpl.cpp:806-1010: an unarmed enemy is fought by rank as any other; a wall is passed by") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 0, Worker(), 1);
	run.world.Add(3, 200, 0, Worker(), 1);
	run.world.Add(4, 100, 0, Worker(), 1).wall = true;
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	KT1_CHECK_EQ(run.TargetOf(1), 3);
	run.world.At(3).rank = 5;                    // the guns would rather have the farther one, and armed or not is not asked
	run.world.Add(5, 250, 0, Soldier(), 1).rank = 5;
	++run.now;
	Walker w = run.W();
	KT1_CHECK_EQ(PickEnemy(w, 1, 0, 0).target, 2);
	for (const int id : {2, 3, 5}) run.world.At(id).alive = false;
	++w.now;
	const Choice c = PickEnemy(w, 1, 0, 0);      // the wall alone: neither a fight nor a halt
	KT1_CHECK_EQ(c.target, Ord::NO_UNIT);
	KT1_CHECK_EQ(c.harmless, Ord::NO_UNIT);
}

KT1_RATE_CASE("AM-WALL", "PARITY:CAiAttackerImpl.cpp:881 BENIGN: a wall is passed by, in sight or as a contact, and hides no enemy behind it") {
	for (const bool enemy : {false, true}) {
		Run run;
		run.world.Add(1, 0, 0, Soldier());
		run.world.Add(2, 100, 0, Worker(), 1).wall = true;
		Body& contact = run.world.Add(3, 120, 0, Worker(), 1);
		contact.wall = true;
		contact.seen = false;
		contact.radar = Sight::Blip;
		if (enemy) run.world.Add(4, 200, 0, Soldier(), 1);
		run.Start(1, 1000, 0);
		run.Step();
		KT1_CHECK(run.ModeOf(1) == (enemy ? Mode::Fight : Mode::Route));
		if (enemy) KT1_CHECK_EQ(run.TargetOf(1), 4);
	}
	Run escort;                                   // a mobile shield halts for any other enemy, not for a wall
	escort.world.Add(1, 0, 0, Escort());
	escort.world.Add(2, 100, 0, Worker(), 1).wall = true;
	escort.Start(1, 1000, 0);
	escort.Step();
	KT1_CHECK(escort.ModeOf(1) == Mode::Route);
}

KT1_RATE_CASE("AM-RADAR-FIGHT", "OR1c: a contact is fought, armed or not, seen before or never; without a contact nothing is") {
	struct { Ord::DefFacts def; Sight radar; Mode mode; } const cases[] = {
		{Soldier(), Sight::Blip, Mode::Fight},       {Worker(), Sight::Blip, Mode::Fight},
		{Soldier(), Sight::SeenBefore, Mode::Fight}, {Worker(), Sight::SeenBefore, Mode::Fight},
		{Soldier(), Sight::None, Mode::Route},       {Worker(), Sight::None, Mode::Route},
	};
	for (const auto& c : cases) {
		Run run;
		run.world.Add(1, 0, 0, Soldier());
		Body& enemy = run.world.Add(2, 140, 0, c.def, 1);
		enemy.seen = false;
		enemy.radar = c.radar;
		run.Start(1, 1000, 0);
		run.Step();
		KT1_CHECK(run.ModeOf(1) == c.mode);
		KT1_CHECK_EQ(run.TargetOf(1), c.mode == Mode::Fight ? 2 : Ord::NO_UNIT);
		if (c.mode != Mode::Fight) continue;
		run.world.At(2).seen = true;                 // it comes into sight: the fight goes on, whatever it is
		run.Steps(3 * run.params.tick);
		KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	}
}

KT1_RATE_CASE("AM-RADAR-LAST", "OR1c: a contact never seen comes behind every enemy of a known kind; of two such the nearer") {
	for (const bool first : {true, false}) {         // offered before the seen one and after it
		const int blip = first ? 2 : 4, known = first ? 4 : 2;
		Run run;
		run.world.Add(1, 0, 0, Soldier());
		Body& near = run.world.Add(blip, 100, 0, Soldier(), 1);
		near.seen = false;
		near.radar = Sight::Blip;
		Body& far = run.world.Add(known, 500, 0, Soldier(), 1);
		far.primary = false;                         // only another weapon takes it, at the last rank
		far.rank = 9;
		Body& third = run.world.Add(5, 90, 0, Soldier(), 1);
		third.seen = false;
		third.radar = Sight::Blip;
		third.rank = 3;                              // its rank would tell its kind: it counts for nothing
		run.Start(1, 1000, 0);
		Walker w = run.W();
		Choice c = PickEnemy(w, 1, 0, 0);
		KT1_CHECK_EQ(c.target, known);
		KT1_CHECK(!c.primary);
		far.radar = Sight::SeenBefore;               // known from before is known
		far.seen = false;
		++w.now;
		KT1_CHECK_EQ(PickEnemy(w, 1, 0, 0).target, known);
		far.alive = false;
		++w.now;
		c = PickEnemy(w, 1, 0, 0);
		KT1_CHECK_EQ(c.target, 5);
		KT1_CHECK(c.primary);                        // weapon 1 still leads the fight
	}
}

KT1_RATE_CASE("AM-ESCORT-HALT", "a pointer-only escort halts at its own place for an enemy within its halt radius, never fights; with the enemy outside it drives on") {
	Run run;
	run.world.Add(1, 0, 0, Escort());
	run.world.Add(2, 100, 0, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Halt);
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 0,0 r1"));
	KT1_CHECK(!Escort().Armed());
	KT1_CHECK_EQ(GuardRadius(Escort(), run.params), 150.0f);
	run.world.At(2).x = 300;                      // outside the halt radius (150): the next pick drives on
	for (int i = 0; i < 4 * run.params.tick && run.ModeOf(1) != Mode::Route; ++i) run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
	KT1_CHECK(run.world.Take().find("drive 1 1000,0") != std::string::npos);
	auto unarmed = Soldier();                     // V19: an unarmed enemy halts it too
	unarmed.reach = 0;
	run.world.Add(3, 100, 0, unarmed, 1);
	for (int i = 0; i < 4 * run.params.tick && run.ModeOf(1) != Mode::Halt; ++i) run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Halt);
	KT1_CHECK_EQ(run.TargetOf(1), 3);
}

KT1_RATE_CASE("AM-ESCORT-PASSIVE", "11-129 an escort without a native pointer pauses for surface threats only") {
	Run run;
	auto escort = Escort();
	escort.primaryRange = 0;
	run.world.Add(1, 0, 0, escort);
	run.world.Add(2, 50, 0, Soldier(), 1).def.Set(Ord::DefFlag::CanFly, true);
	run.world.Add(3, 130, 0, Soldier(), 1);
	run.world.Add(4, 60, 0, Soldier(), 1).below = true;   // V19: nearer, but submerged
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Halt);
	KT1_CHECK_EQ(run.TargetOf(1), 3);
	KT1_CHECK_EQ(run.world.Take(), std::string("goal 1 0,0 r1"));
}

// PARITY:faf-re CUnitPatrolTask.cpp:486-487, CAcquireTargetTask.cpp:506-512, 576; the original passes a building (run 20261223-175831)
KT1_RATE_CASE("AM-HOLD-FIRE", "OR7: on hold fire the unit passes an armed and an unarmed enemy by without a halt") {
	for (const bool armed : {true, false}) {
		Run run;
		run.world.Add(1, 0, 0, Soldier()).holds = true;
		run.world.Add(2, 100, 0, armed ? Soldier() : Worker(), 1);
		run.Start(1, 1000, 0);
		run.world.Take();
		run.Steps(20);
		KT1_CHECK(run.ModeOf(1) == Mode::Route);
		KT1_CHECK_EQ(run.world.Take(), std::string(""));
		KT1_CHECK_EQ(run.world.seenAsks, 0);
	}
}

KT1_RATE_CASE("AM-HOLD-FIRE-LATE", "OR7: hold fire set in a fight: the unit stays on that target, takes no other, and drives on once it is gone") {
	Run run;
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 120, 0, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	run.world.At(1).holds = true;
	run.world.Add(3, 50, 0, Soldier(), 1).rank = -1;   // the guns would rather have it
	run.Steps(40);
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	run.world.At(2).alive = false;
	run.Steps(40);
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
}

KT1_RATE_CASE("AM-BUILDER", "an armed builder repairs near the route; an enemy ends the step; then it drives on") {
	Run run;
	run.world.Add(1, 0, 0, Builder());
	run.world.Add(2, 200, 0, Soldier()).health = 75;     // at the repair threshold: none (PARITY: CUnitPatrolTask.cpp:675)
	run.world.Add(3, 250, 50, Soldier()).health = 74;
	run.world.Add(4, 50, 300, Soldier()).health = 10;    // off the route
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK_EQ(run.world.Take(), std::string("repair 1 3"));
	KT1_CHECK_EQ(run.Events(), std::string("1:pick_due 1:builder_step"));
	run.world.At(1).own = {Ord::OwnKind::Repair, 9};     // the step is now at the front
	run.world.At(1).front = {false, 9};
	const Ord::UnitId own[] = {1};
	run.Step(own);
	KT1_CHECK(run.state.stepping.Contains(1));
	run.world.Add(5, 150, 0, Soldier(), 1);
	for (int i = 0; i < 2 * run.params.tick + 4 && run.world.log.empty(); ++i) run.Step();   // the next pick
	KT1_CHECK_EQ(run.world.Take(), std::string("remove 1 tag9"));
	KT1_CHECK(run.world.At(1).own.kind == Ord::OwnKind::None);
	run.Step();
	KT1_CHECK(!run.state.stepping.Contains(1));
	KT1_CHECK_EQ(run.world.Take(), std::string("drive 1 1000,0"));
}

// PARITY:faf-re CUnitPatrolTask.cpp:626-642: a prop that yields only energy counts too (the port leaves out what the
// stores have no room for)
KT1_RATE_CASE("AM-BUILDER-WRECK", "the nearest map object near the route is reclaimed, a tree without metal too") {
	Run run;
	run.world.Add(1, 0, 0, Builder());
	run.world.wrecks = {{4, 100, 0, 0}, {6, 300, 0, 5}, {8, 200, 0, 5}, {9, 100, 400, 50}};
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK_EQ(run.world.Take(), std::string("reclaim 1 4"));
}

// PARITY:faf-re CUnitPatrolTask.cpp:642, 671, 679, 698-706
KT1_RATE_CASE("AM-BUILDER-ONE-JOB", "repairs, map objects and standing enemies compete by weighted distance, along the whole leg") {
	struct Row {
		float friendX;
		std::vector<Wreck> wrecks;
		const char* want;
	};
	const Row rows[] = {
		{100, {{4, 120, 0, 5}}, "reclaim 1 4"},                  // 100^2 x 2 against 120^2
		{100, {{4, 160, 0, 5}}, "repair 1 2"},                   // 160^2 is more than 100^2 x 2
		{900, {{4, 100, 0, 5}, {-3, 130, 0, 1}}, "reclaim 1 -3"},   // an enemy: 130^2 / 2 against 100^2
		{900, {}, "repair 1 2"},                                 // out of sight (400), on the leg
	};
	for (const Row& row : rows) {
		Run run;
		run.world.Add(1, 0, 0, Builder());
		run.world.Add(2, row.friendX, 0, Soldier()).health = 10;
		run.world.wrecks = row.wrecks;
		run.Start(1, 1000, 0);
		run.world.Take();
		run.Step();
		KT1_CHECK_EQ(run.world.Take(), std::string(row.want));
	}
}

KT1_RATE_CASE("AM-BUILDER-EDGE", "an ally one float step below 90 % of health is repaired; at 90 % and above the farther wreck is taken instead") {
	// PARITY: CUnitPatrolTask.cpp:675, health >= max x 0.9 is skipped
	struct Row { float health; const char* want; };
	const Row rows[] = {{std::nextafter(90.0f, 0.0f), "repair 1 2"}, {90, "reclaim 1 4"}, {std::nextafter(90.0f, 100.0f), "reclaim 1 4"}};
	for (const Row& row : rows) {
		Run run;
		run.config.patrol.repair_threshold = 0.9f;
		run.world.Add(1, 0, 0, Builder());
		run.world.Add(2, 100, 0, Soldier()).health = row.health;
		run.world.wrecks = {{4, 200, 0, 5}};                  // 200^2 is more than 100^2 x 2
		run.Start(1, 1000, 0);
		run.world.Take();
		run.Step();
		KT1_CHECK_EQ(run.world.Take(), std::string(row.want));
	}
}

// PARITY:faf-re CUnitPatrolTask.cpp:549-557
KT1_RATE_CASE("AM-BUILDER-WHO", "OR9a: a carrier with a build rate never works along the way, a commander only in a formation") {
	struct Row { bool helper, chief, formation; const char* want; };
	const Row rows[] = {
		{true, false, false, "reclaim 1 4"},
		{false, false, false, ""},
		{false, false, true, ""},
		{true, true, false, ""},
		{true, true, true, "reclaim 1 4"},
	};
	for (const Row& row : rows) {
		Run run;
		Ord::DefFacts def = Builder();
		def.Set(Ord::DefFlag::PatrolHelper, row.helper);
		def.Set(Ord::DefFlag::Chief, row.chief);
		run.world.formation = row.formation;
		run.world.Add(1, 0, 0, def);
		run.world.wrecks = {{4, 100, 0, 5}};
		run.Start(1, 1000, 0);
		run.world.Take();
		run.Step();
		KT1_CHECK_EQ(run.world.Take(), std::string(row.want));
	}
}

// PARITY:faf-re CUnitPatrolTask.cpp:649 (mMembership): one that could not be reached does not hold the unit for ever
KT1_RATE_CASE("AM-BUILDER-ONCE", "a map object is chosen once per leg; a new order starts again") {
	Run run;
	run.world.Add(1, 0, 0, Builder());
	run.world.wrecks = {{4, 100, 0, 5}, {6, 300, 0, 5}};
	run.Start(1, 1000, 0);
	run.world.Take();
	Walker w = run.W();
	KT1_CHECK(BuilderStep(w, 1, 0, 0) && BuilderStep(w, 1, 0, 0) && !BuilderStep(w, 1, 0, 0));
	KT1_CHECK_EQ(run.world.Take(), std::string("reclaim 1 4; reclaim 1 6"));
	run.Start(1, 1000, 0);
	run.world.Take();
	Walker again = run.W();
	KT1_CHECK(BuilderStep(again, 1, 0, 0));
	KT1_CHECK_EQ(run.world.Take(), std::string("reclaim 1 4"));
}

KT1_RATE_CASE("AM-BUILDER-HOLD", "on hold fire an armed builder leaves the enemy alone and still works along the leg") {
	Run run;
	run.world.Add(1, 0, 0, Builder()).holds = true;
	run.world.Add(5, 150, 0, Soldier(), 1);
	run.world.wrecks = {{4, 100, 0, 5}};
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Route);
	KT1_CHECK_EQ(run.world.Take(), std::string("reclaim 1 4"));
	run.world.At(1).own = {Ord::OwnKind::Reclaim, 9};    // the step is now at the front: the enemy does not end it
	run.world.At(1).front = {false, 9};
	const Ord::UnitId own[] = {1};
	run.Step(own);
	run.Steps(4 * run.params.tick + 4);                  // several picks
	KT1_CHECK(run.state.stepping.Contains(1));
	KT1_CHECK_EQ(run.world.Take(), std::string(""));
	run.world.At(1).holds = false;                       // on free fire the next pick ends it
	run.Steps(2 * run.params.tick + 4);
	KT1_CHECK(run.world.At(1).own.kind == Ord::OwnKind::None);
}

KT1_RATE_CASE("AM-CAP-GROUP", "units sent to one point together drive at the slowest one's speed until their task ends") {
	Run run;
	run.world.Add(1, 0, 0, Soldier(60));
	run.world.Add(2, 20, 0, Soldier(30));
	run.world.Add(3, 40, 0, Soldier(90));
	run.Start(1, 1000, 0);
	run.Start(2, 1000, 0);
	run.Start(3, 800, 0);                         // another point: alone
	Walker w = run.W();
	CapGroups(w);
	KT1_CHECK_EQ(run.world.maxSpeed.size(), size_t(1));
	KT1_CHECK_EQ(run.world.maxSpeed[1], static_cast<float>(30));
	EndTask(w, 1);
	KT1_CHECK_EQ(run.world.maxSpeed[1], static_cast<float>(60));
	KT1_CHECK(run.state.started.empty());
	KT1_CHECK(GroupKey(1000, 0) != GroupKey(static_cast<float>(1000) + static_cast<float>(1) / 4, 0));
}

KT1_RATE_CASE("AM-MOVPAR-LEASH", "MOV-PAR M-8: a chase past the leash drops the target and goes on to the leg end, not back") {
	Run run(0, true);
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 100, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.world.Take();
	run.Step();
	KT1_CHECK(run.ModeOf(1) == Mode::Fight);
	run.world.At(1).x = 420;                      // past the leash (392) from where it left the route
	run.world.At(1).z = 60;
	run.world.At(2).x = 600;
	run.Steps(run.params.tick);
	const std::string log = run.world.Take();
	KT1_CHECK_MSG(log.find("drive 1 1000,0") != std::string::npos, "on to the leg end");
	KT1_CHECK_MSG(log.find("goal 1 0,0") == std::string::npos, "not back first");
}

KT1_RATE_CASE("AM-MOVPAR-STRIP", "the route's strip is for the pick alone; past the leash the same enemy is taken again, and the leash starts anew") {
	Run run(0, true);
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 300, 100, Soldier(), 1);
	run.Start(1, 1000, 0);
	run.Step();
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	run.world.At(2).z = 900;                      // far out of the strip: CUnitPatrolTask.cpp:497-519 asks only at the pick
	run.Steps(4 * run.params.tick);
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	run.world.At(1).x = 420;                      // past the leash, the enemy back in the strip
	run.world.At(2).x = 600;
	run.world.At(2).z = 100;
	run.Steps(run.params.tick + run.params.pickEvery);
	KT1_CHECK_EQ(run.TargetOf(1), 2);             // CUnitPatrolTask.cpp:855-863
	KT1_CHECK_EQ(run.state.resume[run.state.SlotOf(1)].x, 420.0f);
}

KT1_RATE_CASE("AM-MOVPAR-LEASH-3D", "a climb counts in the leash") {
	Run run(0, true);
	run.world.Add(1, 0, 0, Soldier());
	run.world.Add(2, 90, 0, Soldier(), 1);
	run.world.At(1).y = 40;
	run.Start(1, 1000, 0);
	run.Step();
	KT1_CHECK_EQ(run.TargetOf(1), 2);
	KT1_CHECK_EQ(run.state.resume[run.state.SlotOf(1)].y, 40.0f);
	run.world.At(1).x = 300;                      // 300 along and 240 up: 384, inside 392
	run.world.At(1).y = 280;
	run.world.At(2).x = 390;
	run.Steps(run.params.tick);
	KT1_CHECK_EQ(run.state.resume[run.state.SlotOf(1)].x, 0.0f);
	run.world.At(1).y = 300;                      // 260 up: 397, so dropped and, the enemy still beside it, taken anew from here
	run.Steps(run.params.tick + run.params.pickEvery);
	KT1_CHECK_EQ(run.state.resume[run.state.SlotOf(1)].x, 300.0f);
	KT1_CHECK_EQ(run.state.resume[run.state.SlotOf(1)].y, 300.0f);
}

KT1_RATE_CASE("AM-MOVPAR-NOCAP", "MOV-PAR M-8: a plain group attack-move keeps each unit's own speed") {
	Run run(0, true);
	run.world.Add(1, 0, 0, Soldier(60));
	run.world.Add(2, 20, 0, Soldier(30));
	run.Start(1, 1000, 0);
	run.Start(2, 1000, 0);
	Walker w = run.W();
	CapGroups(w);
	KT1_CHECK(run.world.maxSpeed.empty());
	KT1_CHECK(run.state.started.empty());
}

KT1_RATE_CASE("AM-MOVPAR-PICKS", "MOV-PAR M-8: the strip is capped by tier, and picks come no more often than about 0.6 s") {
	Run run(0, true);
	Ord::DefFacts far = Soldier();
	far.primaryRange = 1000;
	KT1_CHECK_EQ(GuardRadius(far, run.params), 320.0f);
	far.tier = 3;
	KT1_CHECK_EQ(GuardRadius(far, run.params), 952.0f);
	KT1_CHECK_EQ(GuardRadius(Soldier(), run.params), run.params.guardFactor * Soldier().primaryRange);
	KT1_CHECK_EQ(run.params.pickEvery, Rate::Every(0.6f));
}

KT1_RATE_CASE("AM-GUARDSCAN", "11-003: a set strip is used uncapped; land anti-air takes the lower factor; ships the next cap") {
	Run run(0, true);
	Ord::DefFacts aa = Soldier();
	aa.Set(Ord::DefFlag::LandAntiAir, true);
	KT1_CHECK_EQ(GuardRadius(aa, run.params), run.params.landAaFactor * aa.primaryRange);
	KT1_CHECK(run.params.landAaFactor < run.params.guardFactor);
	Ord::DefFacts ship = Soldier();
	ship.primaryRange = 1000;
	ship.Set(Ord::DefFlag::Naval, true);
	KT1_CHECK_EQ(GuardRadius(ship, run.params), run.params.tierCap[1]);
	Ord::DefFacts set = ship;
	set.amoveStrip = 2000;
	KT1_CHECK_EQ(GuardRadius(set, run.params), 2000.0f);
}

KT1_CASE("AMOVE-LEASH-DEF", "a unit's own guard return radius is its chase leash; without one the global leash holds") {
	Params p; p.leash = 392;
	Ord::DefFacts d;
	KT1_CHECK(LeashFor(d, p) == 392);                                 // the original's default 50 map units
	d.amoveLeash = 240;
	KT1_CHECK(LeashFor(d, p) == 240);                                 // PARITY:MOVE-ATK-3 GuardReturnRadius set
	p.leash = 0;
	KT1_CHECK(LeashFor(d, p) == 240);
}

KT1_CASE("AMOVE-LEASH-ZERO", "PARITY:MOVE-ATK-3 a GuardReturnRadius of 0 is no chase, not unset: fire in reach, never close") {
	Params p; p.leash = 392;
	Ord::DefFacts unset;                                              // no guard_return_radius: the global leash, chase allowed
	KT1_CHECK(unset.amoveLeash < 0);
	KT1_CHECK(LeashFor(unset, p) == 392);
	KT1_CHECK(ChasePlan(FightPlan::Close, unset) == FightPlan::Close);
	Ord::DefFacts zero; zero.amoveLeash = 0;                          // strategic subs, T4 navy: the original's 0
	KT1_CHECK(ChasePlan(FightPlan::Close, zero) == FightPlan::Drop);
	KT1_CHECK(ChasePlan(FightPlan::TryLine, zero) == FightPlan::TryLine);
	Ord::DefFacts set; set.amoveLeash = 240;
	KT1_CHECK(ChasePlan(FightPlan::Close, set) == FightPlan::Close);
}

namespace {

// a port that answers Front and Engage from what it looked up before the walk, as the engine's does, and drops it at the same calls
struct AheadWorld : World {
	struct Kept { AheadAsk ask; FrontOrder front; Engaged reach, line; };
	std::vector<Kept> kept;
	int used = 0, wrong = 0, walks = 0;
	bool walking = false, sorted = true;

	void LookAhead(std::span<const AheadAsk> asks) override {
		if (asks.empty() && walking) {
			walking = false;
			kept.clear();
			return;
		}
		walking = !asks.empty();
		walks += walking;
		kept.clear();
		for (const AheadAsk& a : asks) {
			sorted = sorted && (kept.empty() || kept.back().ask.unit < a.unit);
			kept.push_back({a, World::Front(a.unit), World::Engage(a.unit, a.target, true, a.onlyWeapon), World::Engage(a.unit, a.target, false, a.onlyWeapon)});
		}
	}
	const Kept* Find(UnitId u) const {
		for (const Kept& k : kept)
			if (k.ask.unit == u) return &k;
		return nullptr;
	}
	FrontOrder Front(UnitId u) override {
		const FrontOrder now = World::Front(u);
		const Kept* k = Find(u);
		if (k == nullptr) return now;
		wrong += k->front.amove != now.amove || k->front.tag != now.tag;
		return k->front;
	}
	Engaged Engage(UnitId u, UnitId t, bool noLine, int32_t only) override {
		const Engaged now = World::Engage(u, t, noLine, only);
		const Kept* k = Find(u);
		if (k == nullptr || k->ask.target == Ord::NO_UNIT || k->ask.target != t || k->ask.onlyWeapon != only) return now;
		const Engaged& was = noLine ? k->reach : k->line;
		++used;
		wrong += was.can != now.can || was.reach != now.reach || was.rank != now.rank;
		return was;
	}
	void RemoveOrder(UnitId u, uint32_t tag) override { kept.clear(); World::RemoveOrder(u, tag); }
	void InsertStep(UnitId u, Ord::OwnKind kind, int32_t target) override { kept.clear(); World::InsertStep(u, kind, target); }
};

void Course(World& world, State& state, const Params& params, const Ord::OrdersConfig& config, std::string& log) {
	Scratch scratch;
	for (int i = 1; i <= 16; ++i) world.Add(i, static_cast<float>(i % 4) * 20, static_cast<float>(i / 4) * 20, i % 5 == 0 ? Builder() : Soldier());
	for (int i = 17; i <= 26; ++i) world.Add(i, 150 + static_cast<float>(i - 17) * 60, static_cast<float>((i * 37) % 120), Soldier(), 1);
	world.At(20).primary = false;
	Ord::Step now = 100;
	for (int i = 1; i <= 16; ++i) {
		Walker w{state, world, params, config.patrol, scratch, now};
		StartTask(w, i, TAG, {900, 0, 40});
	}
	for (int step = 0; step < 40 * params.tick; ++step) {
		++now;
		for (int i = 1; i <= 16; ++i) world.At(i).x += 1.5f;
		if (step % 23 == 0) world.At(17 + step / 23 % 10).alive = false;
		if (step % 11 == 0) world.At(17 + step / 11 % 10).line = !world.At(17 + step / 11 % 10).line;
		if (step % 31 == 0) world.At(1 + step / 31 % 16).front = {step % 2 == 0, TAG + 1};
		Walker w{state, world, params, config.patrol, scratch, now};
		RunWalk(w, {});
		log += world.Take() + "|";
	}
}

} // namespace

KT1_RATE_CASE("AMOVE-AHEAD", "answers looked up before the walk are those of the walk, and the orders it gives are the same") {
	Run plain, ahead;
	AheadWorld world;
	std::string a, b;
	Course(plain.world, plain.state, plain.params, plain.config, a);
	Course(world, ahead.state, ahead.params, ahead.config, b);
	KT1_CHECK(a == b);
	KT1_CHECK(world.sorted && !world.walking);
	KT1_CHECK_EQ(world.wrong, 0);
	KT1_CHECK(world.walks > 10);
	KT1_CHECK(world.used > 100);
	KT1_CHECK(a.find("goal") != std::string::npos);
}

namespace {

// some targets are out of weapon 1's layer, some out of every weapon's
struct LayerWorld final : World {
	EngagedPair Engage2(UnitId u, UnitId t) override {
		EngagedPair p = World::Engage2(u, t);
		if (t % 7 == 0) p = {};
		else if (t % 5 == 0) {
			p.primary = {};
			p.any.rank += 1;      // the other weapon's rank is no better
		}
		return p;
	}
};

} // namespace

KT1_RATE_CASE("AMOVE-PICK-WORTH", "asked for its worth first, a pick is the one the strip's look gives: blips, walls, ties, dead, far from the route, no-rush circle") {
	const KT1::Core::Move::SpeedChoices before = KT1::Core::Move::matchSpeed;
	uint32_t seed = 12345;
	const auto draw = [&seed](uint32_t n) {
		seed = seed * 1664525u + 1013904223u;
		return static_cast<int32_t>((seed >> 16) % n);
	};
	int taken = 0, none = 0, blips = 0, plainAsks = 0, worthAsks = 0;
	for (int round = 0; round < 400; ++round) {
		Run run;
		LayerWorld world;
		world.Add(1, 0, 0, Soldier());
		if (round % 4 == 0) world.path = {{0, 0}, {300, 200}, {700, -100}, {1000, 0}};
		if (round % 3 == 0) world.area = {200, 0, 250};
		const int enemies = 1 + draw(40);
		for (int i = 0; i < enemies; ++i) {
			// on a coarse grid, so that many are equally far
			Body& b = world.Add(2 + i, static_cast<float>(draw(21) * 50), static_cast<float>(draw(13) * 50 - 300), Soldier(), 1);
			b.rank = 1 + draw(3);
			b.primary = draw(3) != 0;
			b.wall = draw(8) == 0;
			b.seen = draw(3) != 0;
			if (!b.seen) b.radar = draw(2) == 0 ? Sight::Blip : Sight::SeenBefore;
		}
		Walker w{run.state, world, run.params, run.config.patrol, run.scratch, run.now};
		StartTask(w, 1, TAG, {1000, 0, 0});
		for (int look = 0; look < 3; ++look) {
			const float x = static_cast<float>(look * 100);
			world.engage2Asks = 0;
			KT1::Core::Move::matchSpeed.amovePick = 0;
			const Choice plain = PickEnemy(w, 1, x, 0);
			plainAsks += world.engage2Asks;
			world.engage2Asks = 0;
			KT1::Core::Move::matchSpeed.amovePick = 1;
			const Choice worth = PickEnemy(w, 1, x, 0);
			worthAsks += world.engage2Asks;
			KT1_CHECK_EQ(worth.target, plain.target);
			KT1_CHECK_EQ(worth.primary, plain.primary);
			KT1_CHECK_EQ(worth.harmless, plain.harmless);
			if (plain.target == Ord::NO_UNIT) ++none;
			else {
				++taken;
				if (world.SightOf(0, plain.target) == Sight::Blip) ++blips;
				world.At(plain.target).alive = false;      // the seen list still holds it
			}
		}
	}
	KT1::Core::Move::matchSpeed = before;
	KT1_CHECK(taken > 300 && none > 20 && blips > 5);
	KT1_CHECK(worthAsks <= plainAsks * 2);
}
