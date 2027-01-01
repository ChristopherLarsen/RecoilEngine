/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitPanel/Condition.h"
#include "Game/KT1/Core/HudUnitPanel/OrderStamp.h"
#include "Game/KT1/Core/HudUnitPanel/Summary.h"

using namespace KT1::Core::HudUnitPanel;

KT1_CASE("HUD-UNIT-FREQUENCY", "changing selections and layout refresh the portrait but never accelerate totals") {
	SummaryClock totals;
	using Pass = SummaryClock::Pass;
	int scans = 0, sampled = 0;
	for (int tick = 0; tick < 64; ++tick) {
		const bool changed = tick < 32;
		const uint32_t seen = OrderStamp();
		OrderGiven();
		KT1_CHECK(RefreshDue(0.0f, 0.25f, seen, OrderStamp()));  // Glass receives an order every tick
		const auto pass = totals.Tick(1.0f / 64, changed);
		if (tick % 16 == 0) {
			KT1_CHECK(pass == Pass::Totals);
			++scans;
			const int n = 1500 - std::min(tick, 32);
			Summary s;
			for (int i = 0; i < n; ++i) {
				s.Add(i % 2 ? Task::Move : Task::Attack, i % 2, i % 2);
				++sampled;
			}
			KT1_CHECK(s.kills == n / 2 && s.veterans == n / 2);
			KT1_CHECK(s.ActivityLine(false) == std::to_string(n / 2) + " attacking, " + std::to_string(n / 2) + " moving");
		} else KT1_CHECK(pass == (changed ? Pass::Portrait : Pass::Skip));
	}
	KT1_CHECK(scans == 4 && sampled == 5920);
}

KT1_CASE("HUD-UNIT-SUMMARY", "count veterans once, sum kills and show the largest activity first") {
	Summary s;
	s.Add(Task::Move, 2, 3);
	KT1_CHECK(s.level == 3 && s.ActivityLine(true) == "moving");
	KT1_CHECK(Capital(s.ActivityLine(true)) == "Moving" && Capital("Idle") == "Idle" && Capital("2 idle") == "2 idle" && Capital("").empty());
	KT1_CHECK(FitClass("HP 12,000/12,000 \xC2\xB7 SH 0").empty() && FitClass("HP 4,000/4,000 \xC2\xB7 JOB 43%").empty());
	KT1_CHECK_EQ(FitClass("HP 9,000/9,000 \xC2\xB7 SH 0 \xC2\xB7 JOB 43%"), "fit1");    // was cut to "J..."
	KT1_CHECK_EQ(FitClass("HP 12,000/12,000 \xC2\xB7 SH 0 \xC2\xB7 JOB 43%"), "fit2");
	KT1_CHECK_EQ(FitClass("Reclaim stopped: store full"), "fit1");
	KT1_CHECK_EQ(FitClass("HP 12,000/12,000 \xC2\xB7 SH 12,000 \xC2\xB7 JOB 43%"), "fit3");
	s.Add(Task::Attack, 4, 0);
	s.Add(Task::Attack, 0, 2);
	s.Add(Task::Idle, 0, 0);
	KT1_CHECK(s.veterans == 2 && s.kills == 6);
	KT1_CHECK(s.ActivityLine(false) == "2 attacking, 1 moving, 1 idle");
	const auto marks = s.Chevrons();
	KT1_CHECK(std::count(marks.begin(), marks.end(), '^') == 5);
	KT1_CHECK(marks.starts_with("<span class=\"uc-chevron lit\">^</span>"));
	KT1_CHECK(marks.ends_with("<span class=\"uc-chevron\">^</span>"));
}

KT1_CASE("HUD-UNIT-NO-IDLE", "a building without orders or work of its own shows no state word; what moves, builds or shoots says Idle") {
	KT1_CHECK(!CanIdle(false, false, false) && CanIdle(true, false, false) && CanIdle(false, true, false) && CanIdle(false, false, true));
	Selection one;
	one.count = one.types = 1;
	Activity rest;
	KT1_CHECK_EQ(Read(one, rest, 10).state, "Idle");
	rest.canIdle = false;
	KT1_CHECK(Read(one, rest, 10).state.empty());
	rest.upgrading = true;            // an extractor at its upgrade still says so
	KT1_CHECK_EQ(Read(one, rest, 10).state, "Upgrading");
	Summary s;
	s.Add(Task::None, 0, 0);
	KT1_CHECK(s.ActivityLine(true).empty() && s.ActivityLine(false).empty());
	s.Add(Task::Idle, 0, 0);
	KT1_CHECK_EQ(s.ActivityLine(false), "1 idle");
}

KT1_CASE("HUD-UNIT-OUTPUT", "factory production excludes transfers, repeat send-offs, destroyed products and recycled IDs") {
	FactoryOutput o;
	o.CreatedFactory(15);
	o.Sent(3, 15);
	o.Started(4, 15);
	o.Sent(4, 17);
	KT1_CHECK(o.Read(15).complete && o.Read(15).count == 0);
	o.Sent(4, 15);
	o.Sent(4, 15);
	o.Started(6, 15);
	o.Forget(6);
	o.Sent(6, 15);
	KT1_CHECK(o.Read(15).count == 1);
	o.Started(8, 15);
	o.Forget(15);
	o.CreatedFactory(15);
	o.Sent(8, 15);
	KT1_CHECK(o.Read(15).count == 0);
	o.Started(12, 17);    // reloaded partway through a match
	o.Sent(12, 17);
	KT1_CHECK(!o.Read(17).complete && o.Read(17).count == 1);
}

KT1_CASE("HUD-UNIT-OUTPUT-MOBILE", "mobile completion, normal handoff and unbuilt transfers cannot credit one another") {
	FactoryOutput o;
	o.CreatedFactory(20);
	o.Started(1, 20, true);
	o.Sent(1, 20);                // no credit for an unrelated send-off
	KT1_CHECK(o.Read(20).count == 0);
	o.Finished(1);
	o.Finished(1);
	o.Finished(2);                // stored or recalled without a witnessed build
	o.Sent(1, 20);
	KT1_CHECK(o.Read(20).count == 1);
	o.Started(3, 20, true);
	o.Forget(20);                 // ownership changed during construction
	o.Finished(3);
	o.Started(4, 20, true);
	o.Finished(4);
	KT1_CHECK(!o.Read(20).complete && o.Read(20).count == 1);
	o.Started(5, 21);
	o.Finished(5);                // ordinary factory must still wait for handoff
	KT1_CHECK(o.Read(21).count == 0);
	o.Sent(5, 21);
	KT1_CHECK(o.Read(21).count == 1);
}

KT1_CASE("HUD-UNIT-BANDS-RESET", "unreadable cards and pending portraits have no stale readings, including zero-valued bands") {
	BandCache shown;
	shown.Set(0, 12, true);
	shown.Set(1, 0, true);
	shown.Set(2, 7, true);
	KT1_CHECK(shown.Get(0) == 12 && shown.Get(1) == 0 && shown.Get(2) == 7);
	shown.Clear();
	KT1_CHECK(!shown.Get(0) && !shown.Get(1) && !shown.Get(2));
	shown.Set(0, 12, true);
	shown.Set(0, 8, false);
	shown.Set(1, -1, true);
	KT1_CHECK(!shown.Get(0) && !shown.Get(1));
}

KT1_CASE("HUD-UNIT-BANDS", "a selected builder shows critical health, a dimmed shield and the live job") {
	// DESIGN: fixtures exercise the original layout's 18 segments and the UI-SPEC §5.7 low-health edge.
	Selection single{1, 1, 25.0f, 100.0f};   // PARITY unitview.lua:529-531: red at 0.25 or below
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
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Stalled: work at 99%");
	doing.work = 100.0f;
	KT1_CHECK_EQ(Read(single, doing, 18).state, "Active");
}

KT1_CASE("HUD-UNIT-JOBS", "unfinished units use build progress, completed repair targets use health and upgrades start at zero") {
	const auto build = TargetJob(0.35f, 20, 100);
	KT1_CHECK(!build.repairing && build.part == 0.35f);
	const auto repair = TargetJob(1, 40, 100);
	KT1_CHECK(repair.repairing && repair.part == 0.4f);
	KT1_CHECK(!TargetJob(1, 100, 100).repairing);
	KT1_CHECK(!TargetJob(1, 0, 0).repairing);
	KT1_CHECK(!UpgradeProgress(false, 1.0f, false, 1.0f));
	KT1_CHECK(!UpgradeProgress(false, {}, true, {}));
	KT1_CHECK(UpgradeProgress(true, 0.0f, false, {}) == 0.0f);
	KT1_CHECK(UpgradeProgress(false, {}, true, 0.45f) == 0.45f);
	KT1_CHECK(UpgradeProgress(true, 1.1f, false, {}) == 1.0f);
	Selection unit{1, 1, 50, 100};
	Activity activity;
	activity.constructing = true;
	activity.job = 0.33f;
	KT1_CHECK(Read(unit, activity, 18).state == "Under construction");
	activity.constructing = false;
	activity.upgrading = true;
	activity.job = 1.2f;
	const auto done = Read(unit, activity, 18);
	KT1_CHECK(done.state == "Upgrading" && done.jobPercent == 100 && done.lit[2] == 18);
	activity.hold = 1.0f;   // an order waits behind the upgrade
	KT1_CHECK(Read(unit, activity, 18).state == "Upgrading");
	activity.hold.reset();
	activity.upgrading = false;
	activity.building = "Engineer";
	activity.repairing = true;
	activity.job = repair.part;
	const auto condition = Read(unit, activity, 18);
	KT1_CHECK(condition.state.starts_with("Repairing") && condition.jobPercent == 40);
}

KT1_CASE("HUD-UNIT-RECLAIM", "private lifetime figures show to owners and observers and retain small fractions") {
	KT1_CHECK(ReclaimLine(false, false, 4.0f, 10.0f).empty());
	KT1_CHECK(ReclaimLine(true, false, {}, {}).empty());
	KT1_CHECK(ReclaimLine(true, false, 0.0f, 0.0f) == "0 Material, 0 Power");
	KT1_CHECK(ReclaimLine(true, false, 0.25f, 150.0f) == "0.3 Material, 150 Power");
	KT1_CHECK(ReclaimLine(false, true, 10.0f, 0.0f) == "10 Material, 0 Power");
}

KT1_CASE("HUD-UNIT-HOVER", "hover follows assisting factories, rejects cycles and clips an owner's UTF-8 name at a character boundary") {
	const auto chain = [](int u) -> QueueSource {
		if (u == 2) return {false, 1};
		if (u == 1) return {true, 0};
		return {u == 0};
	};
	KT1_CHECK(QueueOwner(2, chain) == 0);
	KT1_CHECK(QueueOwner(1, chain) == 0);
	KT1_CHECK(QueueOwner(0, chain) == 0);
	KT1_CHECK(!QueueOwner(4, chain));
	KT1_CHECK(!QueueOwner(1, [](int u) { return QueueSource{true, 1 - u}; }));
	KT1_CHECK(ShortName("Use\xC3\xA9r", 4) == "Use\xC3\xA9");
	KT1_CHECK(ShortName("Amy", 16) == "Amy");
}

KT1_CASE("HUD-ORDER-REFRESH", "a given order refreshes the HUD at once, paused or not (item 7, L20230)") {
	const uint32_t seen = OrderStamp();
	KT1_CHECK(!RefreshDue(0.0f, 0.25f, seen, OrderStamp()));
	OrderGiven();
	KT1_CHECK(RefreshDue(0.0f, 0.25f, seen, OrderStamp()));   // paused: dt stays small, the order still shows
	KT1_CHECK(RefreshDue(0.25f, 0.25f, OrderStamp(), OrderStamp()));
}
