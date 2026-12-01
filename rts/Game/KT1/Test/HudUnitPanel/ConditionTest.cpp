/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitPanel/Condition.h"

using namespace KT1::Core::HudUnitPanel;

KT1_CASE("HUD-UNIT-BANDS", "a selected builder shows critical health, a dimmed shield and the live job") {
	// DESIGN: fixtures exercise the original layout's 18 segments and the UI-SPEC §5.7 low-health edge.
	Selection single{1, 1, 29.0f, 100.0f};
	single.AddShield(72.0f, 100.0f, false);
	Activity doing;
	doing.building = "Factory";
	doing.job = 0.25f;
	auto condition = Read(single, doing, 18);
	KT1_CHECK(condition.critical && condition.dimShield && condition.jobPercent == 25);
	KT1_CHECK(condition.lit[0] == 5 && condition.lit[1] == 0 && condition.lit[2] == 5);
	KT1_CHECK_EQ(condition.state, "Building \xC2\xB7 Factory");

	single.hp = 0.3f;
	condition = Read(single, {}, 18);
	KT1_CHECK(condition.lit[0] == 0 && condition.lit[2] == -1);
	single.hp = 0.31f;
	condition = Read(single, {}, 18);
	KT1_CHECK_EQ(condition.lit[0], 1);
}

KT1_CASE("HUD-UNIT-GROUP", "the group combines shield capacity and suppresses single-unit work") {
	// DESIGN: the group contains one oversupplied shield and one switched-off shield.
	Selection group{3, 2, 300.0f, 600.0f};
	group.AddShield(250.0f, 100.0f, true);
	group.AddShield(50.0f, 100.0f, false);
	Activity doing;
	doing.job = 0.6f;
	doing.hold = 2.0f;
	const auto condition = Read(group, doing, 18);
	KT1_CHECK(!condition.dimShield && !condition.jobPercent);
	KT1_CHECK(condition.lit[0] == 9 && condition.lit[1] == 9 && condition.lit[2] == -1);
	KT1_CHECK_EQ(condition.state, "2 types \xC2\xB7 3 units");
	group.types = 1;
	KT1_CHECK(Read(group, doing, 18).state.empty());
}

KT1_CASE("HUD-UNIT-STATE", "held, reclaim and stalled status take precedence over the ordinary activity") {
	Selection single{1, 1, 100.0f, 100.0f};
	Activity doing;
	doing.hold = 3.0f;
	doing.reclaimFull = 1.0f;
	doing.work = 99.9f;
	doing.active = true;
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Held: tech locked");
	doing.hold.reset();
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Reclaim stopped: store full");
	doing.reclaimFull.reset();
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Stalled: work at 99 %");
	doing.work = 100.0f;
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Active");
}
