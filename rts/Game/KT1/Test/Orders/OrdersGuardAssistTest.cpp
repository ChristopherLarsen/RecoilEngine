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
