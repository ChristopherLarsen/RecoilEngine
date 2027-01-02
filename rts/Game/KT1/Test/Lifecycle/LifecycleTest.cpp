/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <utility>

#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Core/Lifecycle/Detonator.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Rules/Lifecycle/LifecycleConfig.h"

#include "Game/KT1/Core/Lifecycle/Regen.h"
#include "Game/KT1/Core/Lifecycle/Health.h"
#include "Game/KT1/Core/Lifecycle/BuildWatch.h"
#include "Game/KT1/Core/Lifecycle/Stun.h"
#include "Game/KT1/Test/TestIdent.h"
#include <cmath>
#include <limits>
#include <map>
#include <string>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::Lifecycle;

KT1_CASE("LIFE-SPAWN-HEADING", "02-007 only an opted-in default spawn consumes one synchronized heading") {
	std::map<std::string, std::string> params;
	int draws = 0;
	const auto next = [&](int range) { ++draws; return range - 1; };
	KT1_CHECK(SpawnHeading(DEFAULT_SPAWN_FACING, 0, false, false, params, next) == 0);
	params["kt1_spawn_rot_random"] = "1";
	KT1_CHECK(SpawnHeading(0, 0, false, false, params, next) == 0);
	KT1_CHECK(SpawnHeading(1, 16384, false, false, params, next) == 16384);
	KT1_CHECK(SpawnHeading(DEFAULT_SPAWN_FACING, 0, true, false, params, next) == 0);
	KT1_CHECK(SpawnHeading(DEFAULT_SPAWN_FACING, 0, false, true, params, next) == 0);
	KT1_CHECK(draws == 0);
	KT1_CHECK(SpawnHeading(DEFAULT_SPAWN_FACING, 0, false, false, params, next) == 32767);
	KT1_CHECK(draws == 1);
}

KT1_CASE("LIFE-STUN-SCOPE", "RR-6: a gun reloads and a factory builds on during a stun; cargo is held whole") {
	// a gun ready at frame 40, its unit stunned from 10 to 50: ready when the stun ends; as cargo it has all its wait left
	const auto readyAfter = [](bool carried) {
		int ready = 40;
		for (int f = 10; f < 50; ++f) ready += ReloadPush(true, carried);
		return ready;
	};
	KT1_CHECK(readyAfter(false) == 40 && readyAfter(true) == 80 && ReloadPush(false, true) == 0);
	// a factory's progress, a step of work a frame while its orders run
	const auto built = [](bool stunned, bool carried) {
		int steps = 0;
		for (int f = 0; f < 30; ++f) steps += OrdersRun(stunned, carried, true, false) && !HeldAboard(stunned, carried);
		return steps;
	};
	KT1_CHECK(built(false, false) == 30 && built(true, false) == 30 && built(true, true) == 0);
	KT1_CHECK(OrdersRun(true, false, false, true) && !OrdersRun(true, false, false, false));   // an engineer: work in reach, no walk
	KT1_CHECK(!OrdersRun(true, true, false, true) && OrdersRun(false, false, false, false));
	// a mobile factory, a move order in front and two products behind it, ten updates each: CBuilderCAI::SlowUpdate's order
	const auto vehicle = [](bool stunned, bool carried) {
		int products = 2, moved = 0;
		for (int update = 1; update <= 20; ++update) {
			if (HeldAboard(stunned, carried)) continue;
			if (update % 10 == 0) --products;                          // the products come first
			if (OrdersRun(stunned, carried, false, false)) ++moved;    // then the order in front
		}
		return std::pair(products, moved);
	};
	KT1_CHECK(vehicle(true, false) == std::pair(0, 0) && vehicle(false, false) == std::pair(0, 20) && vehicle(true, true) == std::pair(2, 0));
}

KT1_CASE("LIFE-HEALTH-UPDATE", "02-023/024/083: a completion observes new health, invalid fields make no changes") {
	struct Unit {
		float health = 5, maxHealth = 100, captureProgress = 0, paralyzeDamage = 0, buildProgress = 0;
		float finishedHealth = -1;
		bool stunned = false, isDead = false;
		void SetStunned(bool on) { stunned = on; }
		void FinishedBuilding(bool) { finishedHealth = health; }
		void TurnIntoNanoframe() { finishedHealth = -1; }
	} unit;
	HealthUpdate update;
	update.build = 1.5f;
	update.paralyze = 10;
	update.health = 75;
	KT1_CHECK(update.Apply(unit, false));
	KT1_CHECK(unit.finishedHealth == 75 && !unit.stunned && unit.buildProgress == 1);
	update.health = 150;
	update.build = std::numeric_limits<float>::quiet_NaN();
	KT1_CHECK(!update.Apply(unit, false) && unit.health == 75 && unit.buildProgress == 1);
	update.build = -0.1f;
	KT1_CHECK(update.Apply(unit, false) && unit.health == 100 && unit.buildProgress == 0 && unit.finishedHealth < 0);
}

KT1_CASE("LIFE-BUILD-WATCH", "02-084: trigger filters starts, checks health once a second, and drops recycled ids") {
	BuildWatch watch{3, 17, 0.5f, {}};
	watch.Created(1, 2, 17, 1);
	watch.Created(2, 3, 18, 1);
	watch.Created(3, 3, 17, 1);
	watch.Created(4, 3, 17, 2);
	KT1_CHECK_EQ(watch.starts.size(), 2u);
	float hp = 0.49f;
	const auto sample = [&](int, int) { return hp; };
	KT1_CHECK_EQ(watch.Ready(2, 10, sample), -1);
	hp = 0.50f;
	watch.Gone(3);
	KT1_CHECK_EQ(watch.Ready(11, 10, sample), -1);
	KT1_CHECK_EQ(watch.Ready(12, 10, sample), 4);
	watch.Gone(4);
	KT1_CHECK_EQ(watch.Ready(22, 10, sample), -1);
	watch.def = -1;
	watch.Created(5, 3, 18, 23);
	KT1_CHECK_EQ(watch.Ready(23, 10, sample), 5);
}

KT1_CASE("LIFE-OWNER-SIGHT", "02-069: losing contact hides current positions and reacquisition alone cannot restore identity") {
	KT1_CHECK(KnownToOwner(true, false, false, false) == Knowledge::Identified);
	KT1_CHECK(KnownToOwner(false, true, true, true) == Knowledge::Identified);
	KT1_CHECK(KnownToOwner(false, false, true, false) == Knowledge::Hidden);
	KT1_CHECK(KnownToOwner(false, true, true, false) == Knowledge::Contact);
	KT1_CHECK(KnownToOwner(false, true, false, true) == Knowledge::Contact);
}

KT1_CASE("LIFE-FACE-THREAT", "02-069: a new gun faces the greatest threat; a contact goes before a known unit without a gun") {
	FacePick pick;
	KT1_CHECK(pick.Take(ThreatOf(Knowledge::Identified, 0.0f)));      // an extractor goes before the map's centre
	KT1_CHECK(pick.Take(ThreatOf(Knowledge::Contact, 50.0f)));        // a contact counts as one, whatever it is
	KT1_CHECK(!pick.Take(ThreatOf(Knowledge::Identified, 0.5f)));
	KT1_CHECK(pick.Take(ThreatOf(Knowledge::Identified, std::nullopt)));   // of equals the last
	KT1_CHECK(pick.Take(ThreatOf(Knowledge::Identified, 12.0f)));
	KT1_CHECK(!pick.Take(ThreatOf(Knowledge::Contact, 50.0f)));
	KT1_CHECK_EQ(pick.best, 12.0f);
}

KT1_CASE("LIFE-REGEN", "02-095: per-second rates persist until reverted and commanders never heal twice") {
	struct Param { std::variant<bool, float> value; };
	std::map<std::string, Param> params;
	const auto slow = [&](bool commander) { return SlowRegen(7, RegenOverride(params), 0.5f, commander); };
	KT1_CHECK_EQ(slow(false), 7.0f);
	params[REGEN_KEY].value = 0.0f;
	KT1_CHECK_EQ(slow(false), 0.0f);
	params[REGEN_KEY].value = 24.0f;
	KT1_CHECK_EQ(slow(false), 12.0f);
	KT1_CHECK_EQ(slow(true), 0.0f);
	KT1_CHECK_EQ(RegenOverride(params).value_or(13.0f), 24.0f);
	params.erase(REGEN_KEY);
	KT1_CHECK_EQ(slow(false), 7.0f);
	KT1_CHECK_EQ(RegenOverride(params).value_or(13.0f), 13.0f);
}

KT1_CASE("LIFE-UPGRADE-REGEN", "DS-000266: an upgrade's regeneration is read apart from the unit's own rate, and is none once removed") {
	struct Param { std::variant<bool, float> value; };
	std::map<std::string, Param> params;
	KT1_CHECK_EQ(UpgradeRegen(params), 0.0f);
	params[UPGRADE_REGEN_KEY].value = 283.0f;
	KT1_CHECK_EQ(UpgradeRegen(params), 283.0f);
	KT1_CHECK(!RegenOverride(params).has_value());   // the unit's own rate still heals
	params[UPGRADE_REGEN_KEY].value = 0.0f;
	KT1_CHECK_EQ(UpgradeRegen(params), 0.0f);
}

KT1_CASE("LIFE-SITE-SLOPE", "02-120: a single cell samples two edges and larger sites average opposite angles") {
	const auto angle = [](float rise, float run) { return std::atan2(rise, run); };
	const auto hollow = [](float x, float z) { return -32.0f + std::abs(x) + std::abs(z) * 0.5f; };
	const auto one = SiteSlope(1, 1, 8, hollow, angle);
	KT1_CHECK_EQ(one.roll, angle(4, 4));
	KT1_CHECK_EQ(one.pitch, angle(2, 4));
	const auto two = SiteSlope(2, 2, 8, hollow, angle);
	KT1_CHECK_EQ(two.roll, 0.0f);
	KT1_CHECK_EQ(two.pitch, 0.0f);
	const auto plane = SiteSlope(2, 1, 8, [](float x, float z) { return x * 0.25f + z; }, angle);
	KT1_CHECK_EQ(plane.roll, angle(2, 8));
	KT1_CHECK_EQ(plane.pitch, angle(-4, 4));
}

KT1_CASE("LIFE-TILT-WHO", "bug 34: a skirt levelled to the slope turns the structure; one levelled flat or unlevelled does not") {
	KT1_CHECK(TiltsToSlope(true, false, false));    // a factory: StructureUnit.lua 117, flatten
	KT1_CHECK(!TiltsToSlope(true, true, false));    // a missile launcher: HorizontalSkirt stays upright
	KT1_CHECK(!TiltsToSlope(false, false, false));  // a hydrocarbon plant: no flatten, no align
	KT1_CHECK(TiltsToSlope(false, false, true));    // a wall: AlwaysAlignToTerrain
}

KT1_CASE("LIFE-KINDS", "02-069 #6: a list names kinds of unit, of every race and variant, or one unit by its whole code") {
	using KT1::Core::Ident::Listed;
	KT1_CHECK(Listed({"T1-BLD-PD"}, Is("T1-BLD-PD"), "") && Listed({"T2-ABM-A", "T1-BLD-PD"}, Is("T1-BLD-PD", Race::Arachnid, 2), "T1-PD-X"));
	KT1_CHECK(Listed({"T2-ABM-A"}, Is("T2-BLD-TMD"), "T2-ABM-A") && !Listed({"T2-ABM-A"}, Is("T2-BLD-TMD", Race::Grey), "T2-ABM-Y"));
	KT1_CHECK(!Listed({"T1-BLD-PD"}, Is("T2-BLD-PD"), "") && !Listed({"T1-BLD-PD"}, {}, "") && !Listed({}, Is("T1-BLD-PD"), "T1-PD-A"));
}

KT1_CASE("LIFE-CENTRE-ARTY", "V19 T4-MEGA-A, T4-MEGA-Y: experimental static artillery faces the map centre as T2 and T3 artillery do") {
	const KT1::LifecycleConfig config;
	for (const char* code : {"T2-BLD-ARTY", "T3-BLD-ARTY", "T4-BLD-ARTY"}) KT1_CHECK(KT1::Core::Ident::Listed(config.centre_kinds, Is(code), ""));
	for (const char* code : {"T1-LAND-ARTY", "T4-LAND-GIANT", "T4-BLD-SML"}) KT1_CHECK(!KT1::Core::Ident::Listed(config.centre_kinds, Is(code), ""));
}

KT1_CASE("LIFE-DETONATOR", "a walking bomb is armed only by an attack order, capture or reclaim, never on hold fire (XRL0302_Script.lua:107-140, CFireWeaponTask.cpp:32); its trigger counts flat, the edge inside (UnitWeapon.cpp:280-309)") {
	using namespace KT1::Core::Lifecycle;
	KT1_CHECK(!Armed({}));                                  // idle, driving, guarding or patrolling beside an enemy
	KT1_CHECK(Armed({true, false, false}) && Armed({false, true, false}));
	KT1_CHECK(!Armed({true, false, true}) && !Armed({false, true, true}));
	KT1_CHECK(AtTrigger(40.0f, 0.0f, 40.0f) && AtTrigger(24.0f, -32.0f, 40.0f));
	KT1_CHECK(!AtTrigger(40.5f, 0.0f, 40.0f) && !AtTrigger(65.0f, 0.0f, 40.0f));
}

KT1_CASE("LIFE-DETONATOR-WAY", "a walking bomb takes no enemy of its own on its way or standing, in any fire state (CUnitPatrolTask.cpp:486, 511, CAcquireTargetTask.cpp:396, 576)") {
	using KT1::Core::Lifecycle::TakesEnemies;
	KT1_CHECK(!TakesEnemies(true, false) && !TakesEnemies(true, true));
	KT1_CHECK(TakesEnemies(false, false) && !TakesEnemies(false, true));   // any other unit: unless it holds its fire
}

KT1_CASE("LIFE-VALUE", "02-069 #6: name:number entries; 0 when not listed") {
	KT1_CHECK(ValueOf("T2-ABM-X", {"T1-PD-A:2", "T2-ABM-X:3.5"}) == 3.5f && ValueOf("T2-ABM-X", {"T2-ABM:3.5"}) == 0.0f);
	KT1_CHECK(ValueOf("T3-X", {"T1-PD:2", "bad"}) == 0.0f);
}

KT1_RATE_CASE("LIFE-ACTIVATION", "02-116 lock only the two activating walkers for their animation durations") {
	const auto values = ActivationTimes();
	const int sps = testCase.StepsPerSecond();
	KT1_CHECK(KT1::Core::Rate::Every(ValueOf("T4-LAND-MEGA-B-X", values)) == (sps == 30 ? 130 : 43));
	KT1_CHECK(KT1::Core::Rate::Every(ValueOf("T4-LAND-MEGA-C-X", values)) == 5 * sps);
	KT1_CHECK(ValueOf("T4-LAND-MEGA-X", values) == 0 && ValueOf("T4-LAND-MEGA-Y", values) == 0);
}

KT1_CASE("LIFE-ACTIVATION-AFTER-LOAD", "DS-000156: a walker saved while it activates cannot be selected after the load either") {
	struct Unit { bool isDead = false, noSelect = false; };
	std::map<int, Unit> units{{7, {}}, {8, {}}, {9, {true, false}}};   // as loaded: the flag is not in the save
	const std::map<int, int> locked{{7, 130}, {9, 130}, {10, 130}};    // 9 is dead, 10 is gone
	Relock(locked, [&](int id) { const auto it = units.find(id); return it != units.end() ? &it->second : nullptr; });
	KT1_CHECK(units[7].noSelect);
	KT1_CHECK(!units[8].noSelect);   // not activating: selectable as before
	KT1_CHECK(!units[9].noSelect);
}

KT1_CASE("LIFE-SNAP", "02-069 #3/#6: headings snap to whole steps from the start, flooring halves") {
	KT1_CHECK(SnapHeading(0, 1000, 0) == 1000);
	KT1_CHECK(SnapHeading(0, 16000, 16384) == 16384 && SnapHeading(0, 8000, 16384) == 0);
	KT1_CHECK(SnapHeading(0, -8193, 16384) == -16384 && SnapHeading(0, -8192, 16384) == 0 && SnapHeading(0, 8192, 16384) == 16384);
	KT1_CHECK(SnapHeading(100, 100 + 40000, 32768) == static_cast<short>(100 + 32768));
}

KT1_CASE("LIFE-CRASH-CREDIT", "02-079: credit survives the fall but never moves to a new unit or team") {
	KT1_CHECK(SameCrashAttacker(0, 5, 0, 9));
	KT1_CHECK(SameCrashAttacker(1, 9, 1, 9));
	KT1_CHECK(!SameCrashAttacker(0, 10, 0, 9));
	KT1_CHECK(!SameCrashAttacker(1, 5, 0, 9));
}

KT1_CASE("LIFE-QUIET", "a unit that is reclaimed or taken away has no death effects; the job of a killed factory has") {
	const int factoryKilled = -15, lua = -21;   // our own codes: any two causes
	KT1_CHECK(GoesQuietly(true, lua, factoryKilled));
	KT1_CHECK(!GoesQuietly(true, factoryKilled, factoryKilled));
	KT1_CHECK(!GoesQuietly(false, lua, factoryKilled));
}

KT1_CASE("LIFE-LOST", "MR3: a killed unit is lost, one taken away is not; the cargo inside a killed carrier is lost without effects") {
	KT1_CHECK(CountsAsLost(false, false));
	KT1_CHECK(!CountsAsLost(true, false));
	KT1_CHECK(CountsAsLost(true, true));
}

KT1_CASE("LIFE-DEATH-STUN", "a unit that stuns as it dies does not when it is reclaimed or cancelled; killed, or lost inside a killed carrier, it does") {
	KT1_CHECK(DeathStuns(CountsAsLost(false, false), false, false) && DeathStuns(CountsAsLost(true, true), false, true));
	KT1_CHECK(!DeathStuns(CountsAsLost(true, false), false, false) && !DeathStuns(CountsAsLost(true, false), true, false));
	KT1_CHECK(!DeathStuns(true, true, true) && DeathStuns(true, true, false));   // only the bomb needs to be finished
}

KT1_CASE("LIFE-WRECK", "02-070 #3: rebuilt only after a death that leaves a wreck") {
	KT1_CHECK(LeavesWreck(true, -50.0f, 100.0f, 1.0f) && LeavesWreck(true, -100.0f, 100.0f, 1.0f) && LeavesWreck(true, 0.0f, 100.0f, 1.0f));
	KT1_CHECK(!LeavesWreck(true, -101.0f, 100.0f, 1.0f) && !LeavesWreck(false, -1.0f, 100.0f, 1.0f) && !LeavesWreck(true, -1.0f, 0.0f, 1.0f));
}

KT1_CASE("LIFE-DS65-STUN-REGEN", "DS-000065: a stunned finished unit keeps self-regenerating; a unit being built does not") {
	KT1_CHECK(SelfRegenRuns(false, true));
	KT1_CHECK(SelfRegenRuns(false, false));
	KT1_CHECK(!SelfRegenRuns(true, true));
	// 25 HP/s at a half-second slow update, damaged to 1000 of 2000: six stunned updates (3 s) heal 75.
	float h = 1000.0f;
	for (int i = 0; i < 6; ++i) h = RegenStep(h, 2000.0f, 0.0f, SlowRegen(12.5f, {}, 0.5f, false));
	KT1_CHECK(std::fabs(h - 1075.0f) < 1e-3f);
	KT1_CHECK_EQ(RegenStep(1995.0f, 2000.0f, 0.0f, 12.5f), 2000.0f);
	KT1_CHECK_EQ(RegenStep(2000.0f, 2000.0f, 0.0f, 12.5f), 2000.0f);
	KT1_CHECK_EQ(RegenStep(1000.0f, 2000.0f, 0.0f, SlowRegen(12.5f, 0.0f, 0.5f, false)), 1000.0f);
}
