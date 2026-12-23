/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: the original's guard rules between builders (docs/parity/audit-engineer-assist.md in game-build), each
// case with the faf-re anchor it encodes. Read for reference only; the rules are ours.

#include <cmath>
#include <string>
#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/GuardRules.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/PatrolWork.h"
#include "Game/KT1/Core/Orders/QueueRules.h"

using namespace KT1::Core::Orders;

namespace {
constexpr int32_t MAX_UNITS = 1000;

OrderView Order(CommandKind kind, float param) {
	OrderView o;
	o.kind = kind;
	o.numParams = 1;
	o.params[0] = param;
	return o;
}
}

// PARITY:faf-re CUnitGuardTask.cpp:1414, 1567-1569: the guarded unit's focus is an enemy it captures -> the guard issues
// a capture task on the same unit. Several captors then each advance the capture (ECO-010 v3), so two halve the time.
KT1_CASE("ORD-GUARD-CAPTURE", "a guard that can capture joins the guarded unit's capture") {
	const Task task = WorkOf(Order(CommandKind::Capture, 7), WorkFacts{}, MAX_UNITS);
	KT1_CHECK(task.kind == WorkKind::Capture && task.target == 7 && !task.isFeature);
	DefFacts captor, other;
	captor.Set(DefFlag::Captures, true);
	AssistWant w = WantedAssist(task, 1, 2, captor, MAX_UNITS);
	KT1_CHECK(w.wanted && !w.leaveAlone && w.kind == CommandKind::Capture && w.param == 7);
	w = WantedAssist(task, 1, 2, other, MAX_UNITS);                     // cannot capture: nothing to join
	KT1_CHECK(!w.wanted && !w.leaveAlone);
	w = WantedAssist(Task{WorkKind::Capture, 1, false, 2}, 1, 2, captor, MAX_UNITS);   // never itself
	KT1_CHECK(!w.wanted);
	// the inserted capture step ahead of the guard is the family's assist step, so it is kept, not re-given
	std::vector<OrderView> queue{Order(CommandKind::Capture, 7), Order(CommandKind::Guard, 2)};
	queue[0].internal = true;
	const AssistFound found = FindAssistStep(queue, ReachWalk{}, {}, OwnStep{});
	KT1_CHECK(found.step == 0 && found.guard == 1);
	KT1_CHECK_EQ(std::string(WorkKindName(WorkKind::Capture)), std::string("capture"));
}

// Found from the source only (no capture of the running original). PARITY:faf-re CUnitGuardTask.cpp:551-555: a guard
// with the ENGINEER category guarding a unit with the ENGINEER category turns its enemy reaction off; the ACU and the SACU
// carry ENGINEER (UEL0001 Categories). Any other armed guard still fights first.
KT1_CASE("ORD-GUARD-ENGINEER-NO-REACT", "an engineer guarding an engineer never reacts to enemies") {
	DefFacts acu, engineer, tank, pointer;
	acu.reach = 200;                               // armed
	acu.Set(DefFlag::Engineer, true);
	engineer.Set(DefFlag::Engineer, true);
	tank.reach = 200;
	pointer.reach = 200;
	pointer.Set(DefFlag::PointerOnly, true);
	KT1_CHECK(!GuardReacts(acu, &engineer));       // armed ACU guarding an engineer: no chase
	KT1_CHECK(!GuardReacts(acu, &acu));            // ACU guarding an ACU (or SACU): none either
	KT1_CHECK(GuardReacts(acu, &tank));            // guarding a non-engineer: it fights
	KT1_CHECK(GuardReacts(acu, nullptr));          // guarded def unknown: as before
	KT1_CHECK(GuardReacts(tank, &engineer));       // a tank guarding an engineer fights
	KT1_CHECK(!GuardReacts(engineer, &tank));      // unarmed: nothing to fight with
	KT1_CHECK(!GuardReacts(pointer, &tank));       // a pointer-only escort (11-129) as before
}

// PARITY:faf-re CUnitGuardTask.cpp:951-974, 1781: a guard follows once it is farther from the guarded unit than the
// guarded footprint plus half its own GuardScanRadius; 1044-1048: an engineer guard stays put while inside twice its
// MaxBuildDistance of the guarded unit.
KT1_RATE_CASE("ORD-GUARD-FOLLOW-DISTANCE", "follow beyond footprint + half the scan; an engineer holds inside 2 x build distance") {
	const GuardParams p = MakeGuardParams(OrdersConfig{});
	FollowFacts f;
	f.guardedSide = 16;                  // a 2x2 unit
	f.guardScan = 208;                   // PARITY:faf-re blueprints-units.lua: builders 26 map units
	f.ux = 16 + 104;                     // exactly at footprint + scan / 2: stays
	KT1_CHECK(!PlanFollow(f, p).move);
	f.ux = 16 + 104 + 1;                 // beyond: follows
	KT1_CHECK(PlanFollow(f, p).move);
	f.holdWithin = 2 * 40;               // an engineer with build distance 5 map units: holds to 80, but near is larger
	KT1_CHECK(PlanFollow(f, p).move);
	f.guardScan = 0;
	f.guardedSide = 8;
	f.ux = 70;                           // beyond near (8), inside 2 x build distance: the engineer stays put
	KT1_CHECK(!PlanFollow(f, p).move);
	f.ux = 81;                           // beyond 2 x build distance: follows
	KT1_CHECK(PlanFollow(f, p).move);
	f.holdWithin = 0;
	f.ux = 70;                           // the same place, not an engineer: follows
	KT1_CHECK(PlanFollow(f, p).move);
	FollowFacts old;                     // no scan, no footprint: the earlier DESIGN near (half of half the radius)
	old.ux = p.half / 2;
	KT1_CHECK(!PlanFollow(old, p).move);
}

// Found from the source only (no capture of the running original). PARITY:faf-re CUnitGuardTask.cpp:1829-1835
// (TryResolveGuardBuildBlueprint, DispatchMobileBuildTask): when the guarded builder's work is a build whose site does
// not stand yet, the guard issues its own build of the same blueprint at the same cell, so whichever arrives first starts
// the site and the other assists it.
KT1_CASE("ORD-GUARD-MIRROR-BUILD", "a guard of an engineer about to build places the same building itself") {
	DefFacts engineer, factory, tank;
	engineer.Set(DefFlag::IsBuilder, true);
	engineer.Set(DefFlag::Engineer, true);
	factory.Set(DefFlag::IsBuilder, true);
	factory.Set(DefFlag::FactoryOrPlant, true);
	OrderView build;
	build.kind = CommandKind::Build;
	build.id = -42;                                   // the def to build
	build.numParams = 4;
	build.params = {256, 10, 512, 1};
	KT1_CHECK(WantsMirrorBuild(build, false, engineer));    // no site yet: the guard builds it too
	KT1_CHECK(!WantsMirrorBuild(build, true, engineer));    // the site stands: the guard assists it instead
	KT1_CHECK(!WantsMirrorBuild(build, false, tank));       // not a builder
	KT1_CHECK(!WantsMirrorBuild(build, false, factory));    // a factory guard shares the queue instead
	OrderView move = Order(CommandKind::Move, 1);
	KT1_CHECK(!WantsMirrorBuild(move, false, engineer));
	OrderView same = build;
	KT1_CHECK(SameBuild(build, same));
	same.params[3] = 2;                                // another facing
	KT1_CHECK(!SameBuild(build, same));
	same = build;
	same.params[0] = 264;                              // another cell
	KT1_CHECK(!SameBuild(build, same));
	same = build;
	same.id = -43;                                     // another blueprint
	KT1_CHECK(!SameBuild(build, same));
	same = build;
	same.numParams = 3;                                // no facing on one side: position and blueprint decide
	KT1_CHECK(SameBuild(build, same));
}

KT1_RATE_CASE("ORD-STILL-RATE", "RR-27: a unit stands below 1.5 elmos a second, whatever the steps a second") {
	const float step = 1.0f / static_cast<float>(testCase.StepsPerSecond());
	KT1_CHECK(StandsStill(1.4f * step, 0) && !StandsStill(1.6f * step, 0));
	const float still = MakeGuardParams(OrdersConfig{}).stillSpeed;
	KT1_CHECK(still > 1.49f * step && still < 1.51f * step);
}
