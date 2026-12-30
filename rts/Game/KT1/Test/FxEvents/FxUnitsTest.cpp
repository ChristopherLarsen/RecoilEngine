/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/FxEvents/FxLogic.h: a unit's death, damage states, build sets, hidden wrecks and the step, engine-free.

#include "../KT1Test.h"

#include <cmath>

#include "FxTestWorld.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"

using namespace KT1::Test::Fx;
using KT1::Core::Rate;

namespace {

UnitNow Land(int32_t defId) {
	UnitNow u;
	u.pos = {100.0f, 12.0f, 100.0f};
	u.radius = 32.0f;
	u.height = 40.0f;
	u.health = 100.0f;
	u.maxHealth = 100.0f;
	u.box[0] = u.box[1] = u.box[2] = 16.0f;
	u.defId = defId;
	u.team = 2;
	u.allyTeam = 1;
	u.heading = 77;
	return u;
}

// unit def 1: a giant structure with build slot 2; unit def 2: a mobile unit
void Units(Rig& r) {
	r.defs.units.resize(4);
	r.defs.units[1] = {DeathKind::Structure, 2, true, true, 4.0f};
	r.defs.features.assign(2, SynFeatureDef{});
	r.defs.features[1].unitWreck = true;
	r.defs.giantCore = Ref(30);
	r.defs.giantScorchWeapon = 5;
}

void DeathData(Rig& r) {
	DeathConfig& c = r.config.death;
	c.bound_xz_factor = 0.5f;
	c.tick_s = 0.2f;
	c.timed_set = "TS";
	c.selection.push_back({"land", 0.0f, -1.0f, "S", "X", 100.0f});
	c.sequence.push_back({"mobile", 2, 4});
	c.sequence.push_back({"structure", 1, 1});
	c.timed_threshold = 2.0f;
	c.timed_wait_ticks[0] = 1.0f;
	c.timed_wait_ticks[1] = 3.0f;
	c.timed_count_per_legacy[1] = 1.0f;
	c.timed_offset_box_fraction = 0.5f;
	c.timed_pause_ticks = 2;
	c.damage_counts.push_back({0.0f, 2, 1.0f});
	c.damage_states.push_back({"mobile", "1", 0.75f, "D1"});
	c.damage_states.push_back({"mobile", "2", 0.5f, "D2+D3"});
	ResolveDeathPlan(c, r.defs.death);
	for (size_t i = 0; i < r.defs.death.sets.size(); ++i) r.defs.deathSets.push_back(Ref(100 + static_cast<int>(i)));
}

int32_t SetEffect(const Rig& r, const char* name) {
	for (size_t i = 0; i < r.defs.death.sets.size(); ++i)
		if (r.defs.death.sets[i] == name) return 100 + static_cast<int32_t>(i);
	return -2;
}

} // namespace

KT1_RATE_CASE("FXEV-DEATH-ORDER", "a giant's death raises Death, FogDeath, its blast and ring, then CritDeath") {
	Rig r;
	r.AllRows();
	Units(r);
	r.config.death.enabled = false;
	r.Init();
	OnUnitDestroyed(r.Env(10), {7, Land(1)});
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Death>(), Kind<FogDeath>(), Kind<Blast>(), Kind<Scorch>(), Kind<Scorch>(),
		Kind<Scorch>(), Kind<Scorch>(), Kind<Scorch>(), Kind<CritDeath>()}));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 30);
	KT1_CHECK(r.out.spawns[0].priority == Priority::Death);
	KT1_CHECK_EQ(r.out.spawns[0].pos.y, 22.0f);
	KT1_CHECK(r.Get<Blast>().cls == BlastClass::ExperimentalDeath);
	KT1_CHECK_EQ(r.Get<Blast>().weaponDef, -1);
	KT1_CHECK_EQ(r.Get<Scorch>(0).pos.x, 100.0f);
	KT1_CHECK_EQ(r.Get<Scorch>(1).pos.x, 170.0f);
	KT1_CHECK_EQ(r.Get<Scorch>(2).pos.z, 170.0f);
	KT1_CHECK_EQ(r.Get<Scorch>(3).pos.x, 30.0f);
	KT1_CHECK_EQ(r.Get<Scorch>(4).pos.z, 30.0f);
	KT1_CHECK(r.Get<Scorch>(4).source == ScorchSource::Death);
	KT1_CHECK_EQ(r.Get<CritDeath>().heading, 77);
	KT1_CHECK(r.Get<CritDeath>().medium == DeathMedium::Land);
	KT1_CHECK_EQ(r.Get<Death>().finished, 1);
}

// PARITY: lua/defaultexplosions.lua:233-326: an experimental without a script of its own dies by layer and size as any other unit
KT1_RATE_CASE("FXEV-DEATH-GIANT-ONE", "on one timeline a giant has no blast, core or ring beside its death sets") {
	Rig r;
	r.AllRows();
	Units(r);
	r.config.death.enabled = false;
	r.config.death.one_timeline = true;
	r.Init();
	OnUnitDestroyed(r.Env(10), {7, Land(1)});
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Death>(), Kind<FogDeath>(), Kind<CritDeath>()}));
	KT1_CHECK(r.out.spawns.empty());
}

KT1_RATE_CASE("FXEV-DS98-DEATH-SIGHT", "a death is seen at the unit's top: a ship above the water, a submarine under it") {
	for (const float y : {-10.0f, -60.0f}) {
		Rig r;
		r.AllRows();
		Units(r);
		r.config.death.enabled = false;
		r.query.seen = [](void*, const Vec3& p) { return SeenMask(p.y < 0.0f ? 0 : 5); };
		r.Init();
		UnitNow boat = Land(1);
		boat.pos.y = y;
		boat.height = 30.0f;
		OnUnitDestroyed(r.Env(10), {7, boat});
		const SeenMask want = y + boat.height < 0.0f ? 0 : 5;
		KT1_CHECK_EQ(r.Get<Death>().seen, want);
		KT1_CHECK_EQ(r.Get<FogDeath>().seen, want);
		KT1_CHECK_EQ(r.Get<CritDeath>().seen, want);
	}
}

KT1_RATE_CASE("FXEV-DEATH-MARKS", "the crit death asks for one ordinary mark on land and in the shallows, none in other water or in the air, or what its script says") {
	using Footing = UnitNow::Footing;
	struct Place { float y, ground; Footing footing; int marks; };     // elmos
	for (const Place& place : {Place{0.0f, 0.0f, Footing::None, 1}, Place{-4.0f, -4.0f, Footing::Land, 1},
			Place{-40.0f, -40.0f, Footing::Seabed, 0}, Place{0.0f, -40.0f, Footing::None, 0}, Place{200.0f, 0.0f, Footing::None, 0}}) {
		Rig r;
		r.AllRows();
		Units(r);
		r.config.death.enabled = false;
		r.Init();
		r.world.ground = place.ground;
		UnitNow u = Land(1);
		u.pos.y = place.y;
		u.footing = place.footing;
		OnUnitDestroyed(r.Env(10), {7, u});
		KT1_CHECK_EQ(r.Get<CritDeath>().marks, place.marks);
	}
	for (const int marks : {0, 1, 2}) {     // PARITY: units/UAL0401 DeathThread lays none, units/UEL0401/UEL0401_script.lua:344 and :358 two
		Rig r;
		r.AllRows();
		Units(r);
		DeathScriptRow hit{"X", "HIT"}, blast{"X", "BLAST", 0.2f};
		blast.main = true;
		blast.main_marks = marks;
		r.config.death.scripts = {hit, blast};
		DeathData(r);
		r.defs.units[2].deathScript = 0;
		r.Init();
		OnUnitDestroyed(r.Env(10), {7, Land(2)});
		KT1_CHECK_EQ(r.Get<CritDeath>().marks, marks);
	}
}

KT1_RATE_CASE("FXEV-DEATH-SITE", "an unfinished site raises Death marked unfinished and the crit death, no fog death") {
	Rig r;
	r.AllRows();
	Units(r);
	r.config.death.enabled = false;
	r.Init();
	UnitNow site = Land(1);
	site.build = 0.4f;
	site.beingBuilt = true;
	OnUnitDestroyed(r.Env(10), {7, site});
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Death>(), Kind<CritDeath>()}));   // 02-078: a killed site still gets the crit death
	KT1_CHECK_EQ(r.Get<Death>().finished, 0);
	KT1_CHECK(r.out.spawns.empty());
}

KT1_RATE_CASE("FXEV-WRECK-HIDE", "a unit wreck near a land death is hidden until the main blast") {
	Rig r;
	Units(r);
	r.config.death.enabled = false;
	r.Init();
	const int sps = testCase.StepsPerSecond();
	OnUnitDestroyed(r.Env(10), {7, Land(2)});            // mobile: the start delay alone, 0.2 to 0.3 s
	CriteriaRng rng(7);
	const float mainAt = MainBlastAfterS(r.config.criteria, 0.0f, DeathMedium::Land, false, rng);
	const int show = 10 + static_cast<int>(std::ceil(mainAt * static_cast<float>(sps))) + Rate::Steps(0.067f);
	OnFeatureCreated(r.Env(11), 3, 0, {100.0f, 0.0f, 100.0f});      // no unit wreck
	OnFeatureCreated(r.Env(11), 4, 1, {900.0f, 0.0f, 100.0f});      // too far
	OnFeatureCreated(r.Env(11), 5, 1, {110.0f, 0.0f, 100.0f});
	OnFeatureCreated(r.Env(11), 6, 1, {110.0f, 0.0f, 100.0f});      // the death is used up
	KT1_CHECK((r.out.hideFeatures == std::vector<int32_t>{5}));
	for (int step = 11; step < show; ++step) StepFx(r.Env(step));
	KT1_CHECK(r.out.showFeatures.empty());
	StepFx(r.Env(show));
	KT1_CHECK((r.out.showFeatures == std::vector<int32_t>{5}));
	OnUnitDestroyed(r.Env(500), {8, Land(2)});
	StepFx(r.Env(500 + Rate::Steps(2.0f) + 1));          // no wreck came: the wait is dropped
	KT1_CHECK(r.state.hideWaits.empty());
}

KT1_RATE_CASE("FXEV-DEATH-QUIET", "a reclaimed unit bursts, burns and marks nothing; its wreck is not hidden and smokes") {
	Rig r;
	r.AllRows();
	Units(r);
	DeathData(r);
	r.config.death.one_timeline = true;
	r.Init();
	UnitGoneIn gone = {7, Land(1)};                       // the giant structure: the loudest of all
	gone.quiet = true;
	OnUnitDestroyed(r.Env(10), gone);
	OnDeathSets(r.Env(10), gone);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Death>()}));      // what belonged to the unit still ends
	KT1_CHECK_EQ(r.Get<Death>().quiet, 1);
	KT1_CHECK(r.out.spawns.empty() && r.state.pending.empty());
	r.defs.death.wreckSmoke = 0;
	OnFeatureCreated(r.Env(11), 5, 1, {100.0f, 0.0f, 100.0f});
	KT1_CHECK(r.out.hideFeatures.empty());
	KT1_CHECK(!r.state.pending.empty());                  // the wreck's smoke
	KT1_CHECK(r.state.hideWaits.empty());
}

KT1_RATE_CASE("FXEV-DEATH-SETS", "a death's sets wait their drawn ticks and spawn in the order made") {
	Rig r;
	Units(r);
	DeathData(r);
	r.Init();
	const int tick = Rate::Every(r.config.death.tick_s);
	KT1_CHECK_EQ(tick, testCase.StepsPerSecond() == 30 ? 6 : 2);
	OnUnitDestroyed(r.Env(10), {7, Land(2)});
	KT1_CHECK_EQ(r.world.ranges.size(), size_t(1));      // one draw: the wait, 2 to 4 ticks
	KT1_CHECK_EQ(r.world.draws, 0);
	KT1_CHECK(r.out.spawns.empty());
	for (int step = 11; step < 10 + 2 * tick; ++step) StepFx(r.Env(step));
	KT1_CHECK(r.out.spawns.empty());
	StepFx(r.Env(10 + 2 * tick));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK_EQ(r.out.spawns[0].effect, SetEffect(r, "S"));
	KT1_CHECK_EQ(r.out.spawns[1].effect, SetEffect(r, "X"));
	KT1_CHECK_EQ(r.out.spawns[0].pos.y, 12.0f + 2.0f * 8.0f * 0.5f);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<DeathSet>(), Kind<DeathSet>()}));
	KT1_CHECK_EQ(r.Get<DeathSet>().unit, 7);
	KT1_CHECK(r.state.pending.empty());
}

KT1_RATE_CASE("FXEV-PARTS", "a part the caller runs itself is left out of the step, and runs with the same result") {
	Rig r;
	Units(r);
	DeathData(r);
	r.Init();
	const int tick = Rate::Every(r.config.death.tick_s);
	UnitGoneIn gone = {7, Land(2), true};
	OnUnitDestroyed(r.Env(10), gone);                    // setsLater: no draw, nothing queued
	KT1_CHECK(r.world.ranges.empty());
	KT1_CHECK(r.state.pending.empty());
	OnDeathSets(r.Env(10), gone);
	KT1_CHECK_EQ(r.world.ranges.size(), size_t(1));
	KT1_CHECK(!r.state.pending.empty());
	const int due = 10 + 2 * tick;
	StepFx(r.Env(due), PartBit(FxPart::Deaths));
	KT1_CHECK(r.out.spawns.empty());
	StepPart(r.Env(due), FxPart::Build);
	StepPart(r.Env(due), FxPart::Wrecks);
	KT1_CHECK(r.out.spawns.empty());
	StepPart(r.Env(due), FxPart::Deaths);
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK(r.state.pending.empty());
}

KT1_RATE_CASE("FXEV-DEATH-TIMED", "a wide structure's timed hits draw three places and one wait each, then the sets") {
	Rig r;
	Units(r);
	r.defs.units[1].giant = false;
	DeathData(r);
	r.Init();
	const int tick = Rate::Every(r.config.death.tick_s);
	UnitNow u = Land(1);
	u.box[0] = u.box[2] = 24.0f;                         // 3 map units: 3 hits
	OnUnitDestroyed(r.Env(10), {7, u});
	KT1_CHECK_EQ(r.world.draws, 9);
	KT1_CHECK_EQ(r.world.ranges.size(), size_t(4));
	KT1_CHECK_EQ(r.state.pending.size(), size_t(5));
	const int first = 10 + tick;
	KT1_CHECK_EQ(r.state.pending[0].at, first);
	KT1_CHECK_EQ(r.state.pending[1].at, first + tick);
	KT1_CHECK_EQ(r.state.pending[3].at, first + 3 * tick + 2 * tick);
	KT1_CHECK_EQ(r.state.pending[0].set, r.defs.death.timedSet);
}

KT1_RATE_CASE("FXEV-DEATH-TIMED-ANIM", "a building with a death animation is hit until it ends, and its blast follows; a site less than half built has none") {
	// PARITY: lua/defaultexplosions.lua:446-458, lua/sim/units/StructureUnit.lua:583-585, lua/sim/Unit.lua:1575-1577
	const auto run = [&](float animS, bool site, float build, float waits = 1.0f) {
		Rig r;
		Units(r);
		r.defs.units[1].giant = false;
		r.defs.units[1].deathAnimS = animS;
		DeathData(r);
		r.config.death.tick_s = 0.1f;
		r.config.death.timed_wait_ticks[0] = r.config.death.timed_wait_ticks[1] = waits;
		r.config.death.timed_pause_ticks = 3;
		r.Init();
		UnitNow u = Land(1);
		u.box[0] = u.box[2] = 24.0f;                     // 3 map units: 3 hits without an animation
		u.beingBuilt = site;
		u.build = build;
		OnUnitDestroyed(r.Env(10), {7, u});
		std::vector<int32_t> hits, blasts;
		for (const auto& p : r.state.pending) (p.set == r.defs.death.timedSet ? hits : blasts).push_back(p.at - 10);
		return std::pair(hits, blasts);
	};
	const int tick = Rate::Every(0.1f);
	const int ends = Rate::Steps(5.0f);                  // PARITY: XSB1301's 5 s (docs/parity/mac-reads/death-anim-lengths.tsv)
	const auto [hits, blasts] = run(5.0f, false, 1.0f);
	KT1_CHECK(hits.size() > 3 && !blasts.empty());
	KT1_CHECK_EQ(hits.front(), tick);
	KT1_CHECK(hits.back() < ends && hits.back() + tick >= ends);           // the test's waits are one tick each
	KT1_CHECK(blasts.front() >= ends + 3 * tick && blasts.front() <= ends + 4 * tick);
	// longer waits than a tick do not carry the blast past the hull, which goes when its wreck comes
	const int hull = Rate::Steps(KT1::Core::Wrecks::Timing::BuildingSeconds(5.0f, true));
	for (const float waits : {1.0f, 2.0f, 3.0f, 4.0f, 7.0f}) {
		const auto [some, last] = run(5.0f, false, 1.0f, waits);
		KT1_CHECK(some.back() < ends && some.back() + static_cast<int>(waits) * tick >= ends);
		KT1_CHECK(last.front() >= ends + 3 * tick && last.front() <= hull);
	}
	KT1_CHECK_EQ(run(0.0f, false, 1.0f).first.size(), size_t(3));
	KT1_CHECK_EQ(run(5.0f, true, 0.5f).first.size(), size_t(3));
	KT1_CHECK_EQ(run(5.0f, true, 0.6f).first.size(), hits.size());
}

KT1_RATE_CASE("FXEV-DEATH-SEABED", "a unit that stands on the ground in water neither sinks nor has the water blast; afloat or under way it has") {
	using Footing = UnitNow::Footing;
	struct Place { int32_t def; Footing footing; float y; const char* blast; bool sinks; };     // y: elmos; the floor is 5 map units down
	for (const Place& place : {Place{2, Footing::None, 0.0f, "W", true}, Place{2, Footing::None, -20.0f, "", true},
			Place{2, Footing::Seabed, -5.0f, "", false}, Place{2, Footing::Seabed, -8.0f, "", false},
			Place{2, Footing::Seabed, -40.0f, "", false}, Place{2, Footing::Land, -4.0f, "S", false},
			Place{1, Footing::Seabed, -5.0f, "", false}, Place{1, Footing::None, 0.0f, "W", false}}) {
		Rig r;
		r.AllRows();
		Units(r);
		DeathConfig& c = r.config.death;
		c.selection.push_back({"water", 0.0f, -1.0f, "W", "", 0.0f});
		c.sink_above_set = c.sink_surface_set = c.sink_burst_set = "SINK";
		c.one_timeline = true;
		DeathData(r);
		r.Init();
		UnitNow u = Land(place.def);
		u.pos.y = place.y;
		u.footing = place.footing;
		r.world.ground = place.footing == Footing::None ? -40.0f : place.y;
		OnUnitDestroyed(r.Env(10), {7, u});
		std::string blast;
		bool sinks = false;
		for (const PendingSet& p : r.state.pending) {
			const std::string& set = r.defs.death.sets[p.set];
			if (set == "SINK") sinks = true;
			else if (set == "S" || set == "W") blast += set;
		}
		KT1_CHECK_EQ(blast, std::string(place.blast));
		KT1_CHECK_EQ(sinks, place.sinks);
		KT1_CHECK(r.Get<CritDeath>().mainS >= 0.0f);          // the hull's flash comes all the same
	}
}

KT1_RATE_CASE("FXEV-DAMAGE", "a damaged unit's states spawn by the scan, repeat, and stop when it heals") {
	Rig r;
	Units(r);
	DeathData(r);
	r.Init();
	const int scan = Rate::Every(0.5f), repeat = Rate::Every(2.0f);
	UnitNow u = Land(2);
	for (const float health: {60.0f, 40.0f}) {           // two hits between scans: two states
		u.health = health;
		r.world.units[7] = u;
		OnUnitDamaged(r.Env(1), {7, -1, -1, 1.0f});
	}
	StepFx(r.Env(scan + 1));
	KT1_CHECK(r.out.spawns.empty());
	StepFx(r.Env(scan));
	// two states, two emitters each: D1, D1, then D2+D3 twice
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(6));
	KT1_CHECK_EQ(r.out.spawns[0].effect, SetEffect(r, "D1"));
	KT1_CHECK_EQ(r.out.spawns[2].effect, SetEffect(r, "D2"));
	KT1_CHECK_EQ(r.out.spawns[3].effect, SetEffect(r, "D3"));
	KT1_CHECK(r.out.spawns[0].priority == Priority::State);
	KT1_CHECK_EQ(r.world.ranges.size(), size_t(4));
	KT1_CHECK_EQ(r.world.draws, 18);
	StepFx(r.Env(scan * 2));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(6));
	StepFx(r.Env(scan + repeat));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(12));
	r.world.units[7].health = 90.0f;
	StepFx(r.Env(scan + repeat * 2));
	KT1_CHECK_EQ(r.state.damaged.Size(), 0);
}

KT1_RATE_CASE("FXEV-DAMAGE-SKIP", "SF2: a state one hit passes over does not show, until the unit is repaired above it and falls again") {
	Rig r;
	Units(r);
	DeathData(r);
	r.Init();
	const int scan = Rate::Every(0.5f), repeat = Rate::Every(2.0f);
	int step = scan;
	const auto at = [&](float health, float damage) {    // the effects of the next scan; damage 0: no hit
		UnitNow u = Land(2);
		u.health = health;
		r.world.units[7] = u;
		r.out.spawns.clear();
		if (damage > 0.0f) OnUnitDamaged(r.Env(step - 1), {7, -1, -1, damage});
		StepFx(r.Env(step));
		step += scan;
		std::vector<int32_t> effects;
		for (const auto& s: r.out.spawns) effects.push_back(s.effect);
		return effects;
	};
	const std::vector<int32_t> first(2, SetEffect(r, "D1"));
	KT1_CHECK(at(40.0f, 50.0f) == first);                // 90 to 40: the state at 75, not the one at 50
	KT1_CHECK(at(30.0f, 10.0f).empty());                 // still below 50: nothing new
	step += repeat;
	KT1_CHECK(at(30.0f, 0.0f) == first);                 // the repeat leaves it out too
	KT1_CHECK(at(60.0f, 0.0f).empty());                  // repaired above 50
	const auto second = at(45.0f, 15.0f);
	KT1_CHECK_EQ(second.size(), size_t(4));              // and down through it: D2+D3 twice
	KT1_CHECK(second[0] == SetEffect(r, "D2") && second[1] == SetEffect(r, "D3"));
	KT1_CHECK(at(100.0f, 0.0f).empty() && r.state.damaged.Size() == 0);
	KT1_CHECK(at(60.0f, 40.0f).empty());                 // from full health past 75 in one hit: none
	KT1_CHECK(at(45.0f, 15.0f) == second);               // the next step down shows
}

KT1_RATE_CASE("FXEV-BUILD", "build sets are made in unit id order at the slot's period, with draws for refused ones") {
	Rig r;
	Units(r);
	r.config.build.pool_shrink_progress = 0.5f;
	r.defs.buildSlots[2] = {{Ref(40), Ref(41)}, 6, false};
	r.Init();
	UnitNow u = Land(1);
	u.build = 0.25f;
	r.world.units[9] = u;
	r.world.units[3] = u;
	OnUnitCreated(r.Env(1), 9, 1, 0.0f);
	OnUnitCreated(r.Env(1), 3, 1, 0.0f);
	OnUnitCreated(r.Env(1), 4, 2, 0.0f);                 // no slot
	OnUnitCreated(r.Env(1), 5, 1, 1.0f);                 // already built
	KT1_CHECK_EQ(r.state.building.Size(), 2);
	StepFx(r.Env(7));
	KT1_CHECK(r.out.spawns.empty());
	StepFx(r.Env(12));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(4));
	KT1_CHECK_EQ(r.world.draws, 12);
	KT1_CHECK_EQ(r.Get<BuildSet>(0).unit, 3);
	KT1_CHECK_EQ(r.Get<BuildSet>(2).unit, 9);
	KT1_CHECK_EQ(r.Get<BuildSet>(1).effect, 41);
	KT1_CHECK_EQ(r.out.spawns[0].pos.y, 12.0f + 0.5f * 40.0f * 0.25f);
	r.state.budget.SetScale(0.0f);
	StepFx(r.Env(18));
	KT1_CHECK_EQ(r.world.draws, 24);
	KT1_CHECK_EQ(r.Count<BuildSet>(), 4);
	r.defs.buildSlots[2].pool = true;
	r.world.units[3].build = r.world.units[9].build = 0.9f;
	StepFx(r.Env(24));
	KT1_CHECK_EQ(r.world.draws, 24);                     // the pool has shrunk: nothing drawn
	OnUnitFinished(r.Env(25), 9);
	OnUnitDestroyed(r.Env(25), {3, u});
	KT1_CHECK_EQ(r.state.building.Size(), 0);
}

KT1_RATE_CASE("FXEV-BUILD-SIZE", "a build set takes its size from the unit: the pool's stand in a ring on the ground, the others grow with the work") {
	Rig r;
	Units(r);
	r.config.build.pool_shrink_progress = 0.8f;
	r.defs.buildSlots[2] = {{Ref(40)}, 6, true, 0.3f, 0.0f};
	r.Init();
	UnitNow u = Land(1);
	u.build = 0.5f;
	const float unit = r.config.death.map_unit;
	u.box[0] = u.box[2] = 2.0f * unit;
	r.world.units[3] = u;
	OnUnitCreated(r.Env(1), 3, 1, 0.0f);
	StepFx(r.Env(12));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	const auto& ring = r.out.spawns[0];
	KT1_CHECK(std::fabs(ring.length - 1.2f) < 1e-4f);                                              // 0.3 of 2 + 2
	KT1_CHECK(std::fabs(std::hypot(ring.pos.x - u.pos.x, ring.pos.z - u.pos.z) - 1.2f * unit) < 0.1f);
	KT1_CHECK(ring.pos.y <= u.pos.y + 0.3f * unit);
	r.defs.buildSlots[2] = {{Ref(40)}, 6, false, 0.0f, 0.75f};
	StepFx(r.Env(18));
	const auto& foot = r.out.spawns[1];
	KT1_CHECK(std::fabs(foot.length - 1.75f) < 1e-4f);                                             // 1 + 0.75 of 2, half done
	KT1_CHECK(foot.pos.x == u.pos.x && foot.pos.z == u.pos.z);                                     // at its foot, over the middle
	KT1_CHECK(foot.pos.y >= u.pos.y && foot.pos.y <= u.pos.y + 0.5f * 1.75f * unit);
	r.defs.units[1].structure = r.defs.units[1].giant = false;                                      // built by a factory: size 1 at any progress
	StepFx(r.Env(24));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	KT1_CHECK(std::fabs(r.out.spawns[2].length - 1.0f) < 1e-4f);
	KT1_CHECK(r.out.spawns[2].pos.x == u.pos.x && r.out.spawns[2].pos.z == u.pos.z);
	r.defs.units[1].deputy = true;
	StepFx(r.Env(30));
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(4));
	KT1_CHECK(std::fabs(r.out.spawns[3].length - 1.75f) < 1e-4f);
}

KT1_RATE_CASE("FXEV-BUILD-P02", "slot four grows through 80 percent and stops on finish or quiet site removal") {
	const int period = Rate::Every(0.4f);
	for (const bool large: {false, true}) {
		for (const bool cancel: {false, true}) {
			Rig r;
			Units(r);
			r.defs.units[1].buildSlot = 4;
			r.defs.units[1].giant = large;
			r.defs.buildSlots[4] = {{Ref(40), Ref(41), Ref(40)}, period, false, 0.0f, 1.0f};
			r.Init();
			UnitNow& u = r.world.units[3];
			u = Land(1);
			u.beingBuilt = true;
			u.box[2] = large ? 16.0f : 6.0f;
			u.build = 0.8f;
			OnUnitCreated(r.Env(1), 3, 1, u.build);
			StepFx(r.Env(period - 1));
			KT1_CHECK_EQ(r.Count<BuildSet>(), 0);
			StepFx(r.Env(period));
			KT1_CHECK_EQ(r.Count<BuildSet>(), 3);
			KT1_CHECK_EQ(r.Get<BuildSet>(0).effect, 40);
			KT1_CHECK_EQ(r.Get<BuildSet>(1).effect, 41);
			KT1_CHECK_EQ(r.Get<BuildSet>(2).effect, 40);
			const float at80 = large ? 2.6f : 1.6f;
			for (const auto& s: r.out.spawns)
				KT1_CHECK(std::fabs(s.length - at80) < 1e-4f);
			u.build = 0.98f;
			StepFx(r.Env(2 * period));
			KT1_CHECK_EQ(r.Count<BuildSet>(), 6);
			KT1_CHECK_EQ(r.out.spawns.size(), size_t(6));
			if (r.out.spawns.size() == 6) KT1_CHECK(r.out.spawns.back().length > at80);
			if (cancel) {
				OnUnitDestroyed(r.Env(2 * period + 1), {3, u, false, true});
			} else {
				u.build = 1.0f;
				u.beingBuilt = false;
				StepFx(r.Env(3 * period));
				KT1_CHECK_EQ(r.Count<BuildSet>(), 6);
				OnUnitFinished(r.Env(3 * period + 1), 3);
			}
			KT1_CHECK_EQ(r.state.building.Size(), 0);
			// Keep an incomplete fake at the same ID without another create.
			// A stale membership would produce another triplet at this boundary.
			u.build = 0.8f;
			u.beingBuilt = true;
			StepFx(r.Env(4 * period));
			KT1_CHECK_EQ(r.Count<BuildSet>(), 6);
		}
	}
}

KT1_RATE_CASE("FXEV-STEP-ORDER", "a step: the Scale event, then build sets, due death sets and damage states") {
	Rig r;
	Units(r);
	DeathData(r);
	r.defs.buildSlots[2] = {{Ref(40)}, 1, false};
	r.Init();
	const int step = Rate::Every(0.5f) * 2;              // a whole second: the scan and the Scale event
	UnitNow site = Land(1);
	site.build = 0.5f;
	r.world.units[3] = site;
	UnitNow hurt = Land(2);
	hurt.health = 60.0f;
	r.world.units[7] = hurt;
	OnUnitCreated(r.Env(1), 3, 1, 0.0f);
	OnUnitDamaged(r.Env(1), {7, -1, -1, 1.0f});
	OnUnitDestroyed(r.Env(1), {8, Land(2)});
	StartStep(r.Env(step));
	StepFx(r.Env(step));
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Scale>(), Kind<BuildSet>(), Kind<DeathSet>(), Kind<DeathSet>(),
		Kind<DeathSet>(), Kind<DeathSet>()}));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 40);
	KT1_CHECK_EQ(r.out.spawns[1].effect, SetEffect(r, "S"));
	KT1_CHECK_EQ(r.out.spawns[3].effect, SetEffect(r, "D1"));
}

KT1_RATE_CASE("FXEV-ONE-TIMELINE", "with one timeline the criteria death has the sets' size and main time, and the wreck shows with it") {
	Rig r;
	r.AllRows();
	Units(r);
	DeathData(r);
	r.config.death.one_timeline = true;
	r.config.death.wreck_smoke_set = "WS";
	ResolveDeathPlan(r.config.death, r.defs.death);
	r.defs.deathSets.clear();
	for (size_t i = 0; i < r.defs.death.sets.size(); ++i) r.defs.deathSets.push_back(Ref(100 + static_cast<int>(i)));
	r.Init();
	const int main = 2 * Rate::Every(r.config.death.tick_s);     // mobile: 2 ticks
	OnUnitDestroyed(r.Env(10), {7, Land(2)});
	KT1_CHECK_EQ(r.Get<CritDeath>().bound, 2.0f);                // 0.5 x (2 + 2) map units
	KT1_CHECK(std::abs(r.Get<CritDeath>().mainS - static_cast<float>(main) / static_cast<float>(testCase.StepsPerSecond())) < 0.001f);
	KT1_CHECK_EQ(int(r.Get<CritDeath>().marks), 1);
	KT1_CHECK(r.Get<CritDeath>().size[0] == 2.0f && r.Get<CritDeath>().size[2] == 2.0f);
	KT1_CHECK_EQ(r.state.hideWaits.size(), size_t(1));
	const int show = 10 + main + Rate::Steps(r.config.criteria.hide_after_s);
	KT1_CHECK(std::abs(r.state.hideWaits[0].show - show) <= 1);
	OnFeatureCreated(r.Env(11), 5, 1, {110.0f, 0.0f, 100.0f});
	// PARITY: lua/sim/Unit.lua CreateWreckageEffects: floor(0.2 x (2 + 2 + 2)) + 1 = 2 smoking places
	int smokes = 0;
	for (const PendingSet& p : r.state.pending)
		if (p.set == r.defs.death.wreckSmoke) {
			++smokes;
			KT1_CHECK_EQ(p.scale, 0.875f);                       // half way from 0.5 to 1.25
			KT1_CHECK(p.at >= 10 + main);
		}
	KT1_CHECK_EQ(smokes, 2);
	Rig still;                                                   // PARITY: lua/defaultexplosions.lua:682-684: none after a death animation
	still.AllRows();
	Units(still);
	still.config = r.config;
	still.defs.death = r.defs.death;
	still.defs.deathSets = r.defs.deathSets;
	still.defs.units[2].wreckSmokes = false;
	still.Init();
	OnUnitDestroyed(still.Env(10), {7, Land(2)});
	OnFeatureCreated(still.Env(11), 5, 1, {110.0f, 0.0f, 100.0f});
	KT1_CHECK((still.out.hideFeatures == std::vector<int32_t>{5}));
	for (const PendingSet& p : still.state.pending) KT1_CHECK(p.set != still.defs.death.wreckSmoke);
	StepFx(r.Env(10 + main));
	KT1_CHECK_EQ(r.out.spawns.back().length, 2.0f);              // the effect's size number
}

KT1_RATE_CASE("FXEV-WRECK-SHALLOWS", "a wreck in the shallows waits for the main blast and smokes as one on land, killed or reclaimed; in other water it does neither") {
	// PARITY: lua/sim/Unit.lua:1828: the smoke is the Land layer's; faf-re unit/CUnitMotion.cpp:2129: the shallows are Land
	using Footing = UnitNow::Footing;
	struct Place { float y, ground; Footing footing; DeathMedium medium; };     // elmos
	for (const Place& place : {Place{0.0f, 0.0f, Footing::None, DeathMedium::Land}, Place{-4.0f, -4.0f, Footing::Land, DeathMedium::Land},
			Place{-4.0f, -4.0f, Footing::Seabed, DeathMedium::Water}, Place{0.0f, -40.0f, Footing::None, DeathMedium::Water}})
		for (const bool reclaimed : {false, true}) {
			Rig r;
			r.AllRows();
			Units(r);
			r.config.death.one_timeline = true;
			r.config.death.wreck_smoke_set = "WS";
			DeathData(r);
			r.Init();
			r.world.ground = place.ground;
			UnitGoneIn in{7, Land(2)};
			in.now.pos.y = place.y;
			in.now.footing = place.footing;
			in.quiet = reclaimed;
			OnUnitDestroyed(r.Env(10), in);
			const bool land = place.medium == DeathMedium::Land;
			if (!reclaimed) KT1_CHECK(r.Get<CritDeath>().medium == place.medium);
			KT1_CHECK_EQ(r.state.hideWaits.size(), size_t(land));
			OnFeatureCreated(r.Env(11), 5, 1, {110.0f, place.y, 100.0f});
			KT1_CHECK_EQ(r.out.hideFeatures.size(), size_t(land && !reclaimed));     // a reclaimed unit has no blast to wait for
			int smokes = 0;
			for (const PendingSet& p : r.state.pending) smokes += p.set == r.defs.death.wreckSmoke;
			KT1_CHECK_EQ(smokes, land ? 2 : 0);
		}
}

KT1_RATE_CASE("FXEV-DEATH-SCRIPT", "a scripted death plays its steps in place of the sets by size and of the giant's blast") {
	Rig r;
	r.AllRows();
	Units(r);
	DeathConfig& c = r.config.death;
	c.scripts.push_back({"X", "HIT", 0.5f, 3, 0.2f, 0.8f, 0.0f, 1.0f, 1.0f, false});
	c.scripts.push_back({"X", "END", 2.0f, 1, 0.0f, 0.0f, 0.5f, 0.5f, 2.0f, true});
	c.one_timeline = true;
	DeathData(r);
	r.defs.units[1].deathScript = 0;
	r.Init();
	OnUnitDestroyed(r.Env(10), {7, Land(1)});
	KT1_CHECK_EQ(r.Count<Blast>(), 0);
	KT1_CHECK_EQ(r.Count<Scorch>(), 0);
	KT1_CHECK(r.out.spawns.empty());
	KT1_CHECK_EQ(r.state.pending.size(), size_t(4));
	KT1_CHECK_EQ(r.state.pending[1].at, 10 + Rate::Steps(0.5f) + Rate::Steps(0.2f));
	KT1_CHECK_EQ(r.state.pending[3].at, 10 + Rate::Steps(2.0f));
	KT1_CHECK_EQ(r.state.pending[3].scale, 4.0f);                // twice the bound of 2
	KT1_CHECK(std::abs(r.Get<CritDeath>().mainS - 2.0f) < 0.05f);
}

KT1_RATE_CASE("FXEV-CRASH-HIT", "an aircraft killed in flight shows one hit on its hull, when the timelines are one") {
	for (const bool one : {false, true}) {
		Rig r;
		Units(r);
		r.config.death.air_kill_set = "AK";
		r.config.death.one_timeline = one;
		DeathData(r);
		r.Init();
		r.world.units[7] = Land(2);
		KT1_CHECK(RelayCrash(r.Env(10), 7));
		KT1_CHECK_EQ(r.out.spawns.size(), size_t(one ? 1 : 0));
		if (one) KT1_CHECK_EQ(r.out.spawns[0].effect, SetEffect(r, "AK"));
	}
}

namespace {
// a deputy's death as the original's SCUDeath01 (effects/Entities/SCUDeath01/SCUDeath01_script.lua EffectThread): the lights at any
// depth; the smoke ring only if position[2] + 2 > the surface's height; the crater decals 0.25 + 0.55 s after the start, 20 wide,
// cut off at 1200, duration 0; and its hull's own blast, on land only (lua/defaultexplosions.lua CreateScalableUnitExplosion)
void Deputy(Rig& r) {
	r.AllRows();
	Units(r);
	DeathConfig& c = r.config.death;
	DeathScriptRow lights{"X", "LIGHTS"}, ring{"X", "RING"}, blast{"X", "BLAST", 0.2f}, crater{"X", ""};
	ring.depth = 2.0f;
	blast.depth = 0.0f;
	blast.main = true;
	crater.at_s = 0.8f;
	crater.mark = 20.0f;
	crater.mark_cut = 1200.0f;
	c.scripts = {lights, ring, blast, crater};
	c.sink_above_set = c.sink_surface_set = c.sink_burst_set = "SINK";
	c.one_timeline = true;
	DeathData(r);
	r.defs.units[2].deathScript = 0;
	r.Init();
}
} // namespace

KT1_RATE_CASE("FXEV-DEATH-SCRIPT-MARK", "a death script lays its own crater at its time, of its size, cut-off and life") {
	for (const float life : {0.0f, 30.0f}) {
		Rig r;
		Deputy(r);
		r.defs.death.marks[0].lifeS = life;
		OnUnitDestroyed(r.Env(10), {7, Land(2)});
		const int at = 10 + Rate::Steps(0.8f);
		StepFx(r.Env(at - 1));
		KT1_CHECK_EQ(r.Count<Scorch>(), 0);
		StepFx(r.Env(at));
		KT1_CHECK_EQ(r.Count<Scorch>(), 1);
		const Scorch mark = r.Get<Scorch>();
		KT1_CHECK(mark.source == ScorchSource::Script && mark.weaponDef == -1);
		KT1_CHECK(mark.pos.x == 100.0f && mark.pos.z == 100.0f);
		KT1_CHECK_EQ(mark.size, 160.0f);                         // 20 map units
		KT1_CHECK_EQ(mark.cutoff, 9600.0f);                      // 1200 map units
		KT1_CHECK_EQ(mark.lifeS, life > 0.0f ? life : -1.0f);    // 0 in the row: for good
		StepFx(r.Env(at + 1));
		KT1_CHECK_EQ(r.Count<Scorch>(), 1);
		KT1_CHECK(r.state.pending.empty());
	}
}

KT1_RATE_CASE("FXEV-DEATH-SCRIPT-BLAST", "a death script plays a large look at its time and place, for the dead unit's side, and lays no mark with it") {
	Rig r;
	r.AllRows();
	Units(r);
	DeathScriptRow lights{"X", "LIGHTS"}, shell{"X", ""}, unknown{"X", ""};
	shell.at_s = 4.3f;                                       // PARITY: SIFExperimentalStrategicDeath01_script.lua:18-28
	shell.blast = "lch_dz";
	unknown.at_s = 4.3f;
	unknown.blast = "nothing";
	r.config.death.scripts = {lights, shell, unknown};
	r.config.death.one_timeline = true;
	DeathData(r);
	r.defs.units[2].deathScript = 0;
	r.Init();
	UnitNow u = Land(2);
	u.allyTeam = 3;
	OnUnitDestroyed(r.Env(10), {7, u});
	const int at = 10 + Rate::Steps(4.3f);
	StepFx(r.Env(at - 1));
	KT1_CHECK_EQ(r.Count<ScriptBlast>(), 0);
	StepFx(r.Env(at));
	KT1_CHECK_EQ(r.Count<ScriptBlast>(), 1);
	const ScriptBlast blast = r.Get<ScriptBlast>();
	KT1_CHECK(blast.tree == ScriptTree::LchDz && blast.weaponDef == -1 && blast.allyTeam == 3);
	KT1_CHECK(blast.pos.x == 100.0f && blast.pos.z == 100.0f);
	KT1_CHECK_EQ(r.Count<Scorch>(), 0);
	KT1_CHECK(r.state.pending.empty());
}

KT1_RATE_CASE("FXEV-DEATH-SCRIPT-DEPTH", "a scripted death plays on the sea floor: each step down to its own depth, with no sinking effects") {
	struct Place { float deep; bool ring, land; };               // map units of water over the unit
	for (const Place& place : {Place{-1.0f, true, true}, Place{0.5f, true, false}, Place{1.5f, true, false}, Place{2.0f, false, false},
			Place{30.0f, false, false}}) {
		Rig r;
		Deputy(r);
		UnitNow u = Land(2);
		if (!place.land) {
			u.pos.y = -place.deep * 8.0f;
			r.world.ground = u.pos.y;
		}
		OnUnitDestroyed(r.Env(10), {7, u});
		const auto Plays = [&](const char* set) {
			int n = 0;
			for (const PendingSet& p : r.state.pending) n += p.set >= 0 && r.defs.death.sets[p.set] == set ? 1 : 0;
			return n;
		};
		KT1_CHECK_EQ(Plays("LIGHTS"), 1);
		KT1_CHECK_EQ(Plays("RING"), place.ring ? 1 : 0);
		KT1_CHECK_EQ(Plays("BLAST"), place.land ? 1 : 0);
		KT1_CHECK_EQ(Plays("SINK"), 0);
		KT1_CHECK(std::abs(r.Get<CritDeath>().mainS - 0.2f) < 0.05f);     // the blast's time, played or not
		StepFx(r.Env(10 + Rate::Steps(0.8f)));
		KT1_CHECK_EQ(r.Count<Scorch>(), 1);
		KT1_CHECK_EQ(r.Get<Scorch>().pos.y, u.pos.y);
	}
}

KT1_RATE_CASE("FXEV-DEATH-SCRIPT-BURN", "a script's mark is a crater, or a scorch when its row says so") {
	// PARITY: SIFExperimentalStrategicDeath01_script.lua:43: the experimental launcher's death leaves a scorch, 70 wide
	for (const bool burn : {false, true}) {
		Rig r;
		r.AllRows();
		Units(r);
		DeathScriptRow own{"X", "", 0.5f};
		own.mark = 70.0f;
		own.mark_burn = burn;
		r.config.death.scripts = {own};
		DeathData(r);
		r.defs.units[2].deathScript = 0;
		r.Init();
		OnUnitDestroyed(r.Env(10), {7, Land(2)});
		StepFx(r.Env(10 + Rate::Steps(0.5f)));
		KT1_CHECK(r.Get<Scorch>().source == (burn ? ScorchSource::ScriptScorch : ScorchSource::Script));
	}
}

KT1_RATE_CASE("FXEV-DEATH-MARKS-ALONE", "a script of marks alone comes with the unit's ordinary death") {
	// PARITY: projectiles/AIFQuantumWarhead02/AIFQuantumWarhead02_script.lua:33-36 (XAB1401's death weapon): 50 wide, for good, beside the
	// structure's own death; units/URS0201/URS0201_script.lua:129-155: three ordinary marks on land
	const auto Sets = [](bool script, int& marks, int& ordinary) {
		Rig r;
		r.AllRows();
		Units(r);
		DeathScriptRow own{"X", "", 0.5f};
		own.mark = 50.0f;
		own.main = true;
		own.main_marks = 3;
		if (script) r.config.death.scripts = {own};
		DeathData(r);
		r.defs.units[2].deathScript = script ? 0 : -1;
		r.Init();
		OnUnitDestroyed(r.Env(10), {7, Land(2)});
		ordinary = r.Get<CritDeath>().marks;
		int sets = 0;
		marks = 0;
		for (const PendingSet& p : r.state.pending) ++(MarkOfSet(p.set) >= 0 ? marks : sets);
		return sets;
	};
	int marks = 0, ordinary = 0;
	const int without = Sets(false, marks, ordinary);
	KT1_CHECK(without > 0 && marks == 0 && ordinary == 1);
	KT1_CHECK_EQ(Sets(true, marks, ordinary), without);
	KT1_CHECK(marks == 1 && ordinary == 3);
}

KT1_RATE_CASE("FXEV-DEATH-SCRIPT-AIR", "a scripted unit killed in the air, or not yet built, has the ordinary death") {
	for (const bool air : {false, true}) {
		Rig r;
		Deputy(r);
		UnitNow u = Land(2);
		if (air) u.pos.y = 400.0f;
		else u.beingBuilt = true;
		OnUnitDestroyed(r.Env(10), {7, u});
		for (const PendingSet& p : r.state.pending) KT1_CHECK(p.set >= 0 && r.defs.death.sets[p.set] != "LIGHTS");
	}
}
