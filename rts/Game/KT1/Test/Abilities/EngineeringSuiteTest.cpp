/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engineering suite cases (10-096): the suite's tabs, the build gate and the reach of a command queue.

#include <optional>
#include <vector>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
using KT1::Core::HudBuild::MenuTab;
using KT1::Core::HudBuild::RequiredSuite;
}

KT1_CASE("INSTALL-WAIT-REPLACE", "waiting keeps a running install (its helpers go on) but cannot start a queued one or retain a replaced one") {
	const auto queued = PlanTask(false, false, true, false);
	KT1_CHECK(!queued.begin && !queued.step);
	const auto paused = PlanTask(true, false, true, true);
	KT1_CHECK(!paused.cancel && !paused.begin && paused.step);   // paid and helped, the own rate apart
	KT1_CHECK(!PlanTask(true, false, true, true, true).step);
	const auto resumed = PlanTask(true, true, false, true);
	KT1_CHECK(!resumed.cancel && !resumed.begin && resumed.step);
	const auto changed = PlanTask(true, false, true, false);
	KT1_CHECK(changed.cancel && !changed.begin && !changed.step);
	const auto next = PlanTask(true, true, false, false);
	KT1_CHECK(next.cancel && next.begin && next.step);
}

KT1_CASE("INSTALL-REFUSES-ORDERS", "a running upgrade refuses a player's order that clears the queue; Stop, Shift and switches pass") {
	constexpr int32_t STOP = 0, WAIT = 5, FIRE_STATE = 45, MOVE = 10, ATTACK = 20, FORMATION = 39410, INSTALL = 39201, REMOVE_SLOT = 39251;
	std::optional<TaskNow> task;
	KT1_CHECK(!UpgradeHolds(task, MOVE, false));            // none runs: also one waiting behind another order
	task = TaskNow{};
	for (const Task kind: {Task::Install, Task::Remove}) {
		task->kind = static_cast<int32_t>(kind);
		for (const int32_t cmd: {MOVE, ATTACK, FORMATION, INSTALL, REMOVE_SLOT, -12}) {
			KT1_CHECK(UpgradeHolds(task, cmd, false));
			KT1_CHECK(!UpgradeHolds(task, cmd, true));
		}
		for (const int32_t cmd: {STOP, WAIT, FIRE_STATE}) KT1_CHECK(!UpgradeHolds(task, cmd, false));
	}
	task->kind = static_cast<int32_t>(Task::Teleport);
	KT1_CHECK(!UpgradeHolds(task, MOVE, false));
}

KT1_CASE("INSTALL-BLOCKED", "a transported unit holds an active task, but still cancels a replaced one") {
	const auto start = PlanTask(false, true, false, false, true);
	KT1_CHECK(!start.cancel && !start.begin && !start.step);
	const auto hold = PlanTask(true, true, false, true, true);
	KT1_CHECK(!hold.cancel && !hold.begin && !hold.step);
	const auto replace = PlanTask(true, true, false, false, true);
	KT1_CHECK(replace.cancel && !replace.begin && !replace.step);
	const auto resume = PlanTask(true, true, false, true, false);
	KT1_CHECK(!resume.cancel && !resume.begin && resume.step);
}

KT1_CASE("13-095-ARRIVAL-QUEUE", "an install queued during arrival only starts when reissued on landing") {
	const auto incoming = PlanTask(false, true, false, false, true);
	KT1_CHECK(!incoming.begin && !incoming.step);
	const auto landed = PlanTask(false, true, false, false, false);
	KT1_CHECK(landed.begin && landed.step && !landed.cancel);
}

KT1_CASE("ENGINEERING-SUITE-TAB", "T3 and T4 use distinct tabs and share the final engineering suite (10-096)") {
	KT1_CHECK_EQ(SuiteTab(false, false), 0);
	KT1_CHECK_EQ(SuiteTab(true, false), 1);
	KT1_CHECK_EQ(SuiteTab(true, true), 2);
	KT1_CHECK_EQ(MenuTab(1.0f), 0);
	KT1_CHECK_EQ(MenuTab(2.0f), 1);
	KT1_CHECK_EQ(MenuTab(3.0f), 2);
	KT1_CHECK_EQ(MenuTab(4.0f), 3);
	KT1_CHECK_EQ(RequiredSuite(1.0f), 0);
	KT1_CHECK_EQ(RequiredSuite(2.0f), 1);
	KT1_CHECK_EQ(RequiredSuite(3.0f), 2);
	KT1_CHECK_EQ(RequiredSuite(4.0f), 2);
}

KT1_CASE("ENGINEERING-SUITE-MARK", "cmd_suite holds a tier 1 structure back until its suite, and opens nothing early") {
	using KT1::Core::HudBuild::CommanderSuite;
	using KT1::Core::HudBuild::Def;
	KT1_CHECK_EQ(RequiredSuite(1.0f, std::nullopt), 0);
	KT1_CHECK_EQ(RequiredSuite(1.0f, 2.0f), 1);
	KT1_CHECK_EQ(RequiredSuite(3.0f, 2.0f), 2);
	KT1_CHECK(!BuildTabAllowed(RequiredSuite(1.0f, 2.0f), SuiteTab(false, false)));
	KT1_CHECK(BuildTabAllowed(RequiredSuite(1.0f, 2.0f), SuiteTab(true, false)));
	Def generator, store, launcher;
	generator.params["tier"] = "1";
	store.params["tier"] = "1";
	store.params["cmd_suite"] = "2";
	launcher.params["tier"] = "4";
	KT1_CHECK_EQ(CommanderSuite(generator), 0);
	KT1_CHECK_EQ(CommanderSuite(store), 1);
	KT1_CHECK_EQ(CommanderSuite(launcher), 2);
}

KT1_CASE("ENGINEERING-SUITE-GATE", "BuildTabAllowed refusals: tab 2 needs ENG3, tab 1 needs ENG2, tab 0 always (10-096)") {
	KT1_CHECK(!BuildTabAllowed(2, SuiteTab(false, false)));
	KT1_CHECK(!BuildTabAllowed(2, SuiteTab(true, false)));
	KT1_CHECK(BuildTabAllowed(2, SuiteTab(true, true)));
	KT1_CHECK(!BuildTabAllowed(1, SuiteTab(false, false)));
	KT1_CHECK(BuildTabAllowed(1, SuiteTab(true, false)));
	KT1_CHECK(BuildTabAllowed(0, SuiteTab(false, false)));
	// a queued install lifts the reach the new order sees; a queued removal drops it (10-096)
	const std::vector<int> eng2{1}, eng3{2}, gone{1, -1};
	KT1_CHECK(BuildTabAllowed(1, ReachTab(SuiteTab(false, false), eng2)));
	KT1_CHECK(!BuildTabAllowed(2, ReachTab(SuiteTab(false, false), eng2)));
	KT1_CHECK(BuildTabAllowed(2, ReachTab(SuiteTab(false, false), eng3)));
	KT1_CHECK(!BuildTabAllowed(1, ReachTab(SuiteTab(true, false), gone)));
	const int superUnit = RequiredSuite(4.0f);
	KT1_CHECK(!BuildTabAllowed(superUnit, SuiteTab(true, false)));
	KT1_CHECK(BuildTabAllowed(superUnit, SuiteTab(true, true)));
	KT1_CHECK(BuildTabAllowed(superUnit, ReachTab(SuiteTab(true, false), eng3)));
	KT1_CHECK(!BuildTabAllowed(superUnit, ReachTab(SuiteTab(true, true), gone)));
}

KT1_CASE("ENGINEERING-SUITE-REACH", "ReachTab: {1}->1, {1,2}->2, {2,-1}->0, {1,-1,2}->2 (10-096)") {
	const std::vector<int> none, one{1}, both{1, 2}, removed{2, -1}, mixed{1, -1, 2};
	KT1_CHECK_EQ(ReachTab(0, one), 1);
	KT1_CHECK_EQ(ReachTab(0, both), 2);
	KT1_CHECK_EQ(ReachTab(0, removed), 0);
	KT1_CHECK_EQ(ReachTab(0, mixed), 2);
	KT1_CHECK_EQ(ReachTab(1, none), 1);
	KT1_CHECK_EQ(ReachTab(2, removed), 0);
}
