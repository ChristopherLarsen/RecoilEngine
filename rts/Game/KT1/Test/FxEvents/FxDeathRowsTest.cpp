/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// WVFX-DTH-001 v6, rows I J K M O Q, against Core/FxEvents. The expected values are the original's: its death scripts
// (FAF lua/defaultexplosions.lua and lua/sim/Unit.lua, read for reference) and the released pack G0-WVFXDTH-v6 (game
// repo, parity/pack). The config below holds the pack's values; the set names are the pack's set codes.

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "FxTestWorld.h"

using namespace KT1::Test::Fx;
using KT1::Core::Rate;

namespace {

constexpr float MU = 8.0f;
constexpr int START = 30;

struct DeathRig : Rig {
	DeathRig() {
		DeathConfig& c = config.death;
		c.tick_s = 0.1f;                                  // pack: waits in ticks
		c.bound_xz_factor = 0.25f;                        // pack [explosion_constants] bound_xz_factor
		c.selection = {                                   // pack [explosion_selection]
			{"land", 0.0f, 1.1f, "S1", "", 0.0f}, {"land", 1.1f, 3.75f, "S2", "", 0.0f}, {"land", 3.75f, -1.0f, "S3", "", 0.0f},
			{"water", 0.0f, 2.0f, "S5", "S7", 1.0f}, {"water", 2.0f, -1.0f, "S6", "", 0.0f},
		};
		for (const char* kind: {"mobile", "structure", "command", "sea", "sub"})
			c.sequence.push_back({kind, 0, 5});           // pack [death_sequence]
		c.sequence.push_back({"air", 0, 0});
		c.timed_set = "H1";
		c.air_kill_set = "H2";
		c.timed_threshold = 1.0f;                         // pack structure_timed_threshold_legacy_xz
		c.timed_wait_ticks[0] = 1.0f;                     // pack structure_timed_wait_ticks
		c.timed_wait_ticks[1] = 2.0f;
		c.timed_pause_ticks = 3;                          // pack structure_pause_before_final_ticks
		c.timed_count_per_legacy[0] = 0.75f;              // pack structure_timed_count_per_legacy_bxyz
		c.timed_count_per_legacy[1] = 2.0f;
		c.timed_offset_box_fraction = 0.8f;
		c.sink_above_set = "H2";                          // pack [sinking] surface_rule
		c.sink_surface_set = "K1";
		c.sink_burst_set = "K3";
		c.sink_bubble_set = "K2";
		c.damage_counts = {{0.0f, 1, 1.0f}, {10.0f, 2, 1.5f}, {20.0f, 3, 2.0f}};   // pack [damage_counts]
		c.damage_states = {{"mobile", "1", 0.75f, "D1"}, {"mobile", "2", 0.5f, "D3"}, {"mobile", "3", 0.25f, "D5"}};
		ResolveDeathPlan(c, defs.death);
		for (size_t i = 0; i < defs.death.sets.size(); ++i)
			defs.deathSets.push_back(Ref(100 + static_cast<int>(i)));
		defs.units.resize(3);
		defs.units[0].deathKind = DeathKind::Mobile;
		defs.units[1].deathKind = DeathKind::Structure;
		defs.units[2].deathKind = DeathKind::Sea;
		Init();
	}

	// sizes in map units
	static UnitNow Unit(int32_t defId, float sx, float sy, float sz, float y = 12.0f) {
		UnitNow u;
		u.pos = {512.0f, y, 512.0f};
		u.box[0] = sx * MU;
		u.box[1] = sy * MU;
		u.box[2] = sz * MU;
		u.health = u.maxHealth = 100.0f;
		u.defId = defId;
		u.team = 0;
		u.allyTeam = 0;
		return u;
	}

	void Step(int step) {
		state.budget.NewStep(step);
		StepFx(Env(step));
	}

	int Spawned(const char* set) const {
		for (size_t i = 0; i < defs.death.sets.size(); ++i)
			if (defs.death.sets[i] == set) {
				const int effect = 100 + static_cast<int>(i);
				return static_cast<int>(std::count_if(out.spawns.begin(), out.spawns.end(),
					[effect](const auto& s) { return s.effect == effect; }));
			}
		return 0;
	}

	// one death at START, then every step until nothing is queued
	void Kill(const UnitNow& u, int32_t id = 7) {
		OnUnitDestroyed(Env(START), {id, u});
		for (int step = START; step < START + 40 * Rate::Every(1.0f); ++step)
			Step(step);
	}
};

} // namespace

// Original: defaultexplosions.lua:439-465 (CreateTimedStuctureUnitExplosion: floor(0.75 x legacy XYZ radius x a random
// whole number 2..4), and `for i = 0, n` makes one more); :144-157 (the legacy radius is (x + y + z) x 0.333).
KT1_RATE_CASE("WVFX-DTH-001-I", "a wide structure: hit explosions in the pack's count range, then the base set") {
	const float boxes[][3] = {{2.0f, 2.0f, 2.0f}, {1.5f, 9.0f, 1.5f}, {4.0f, 1.0f, 4.0f}, {3.0f, 3.0f, 3.0f}};
	for (const auto& b: boxes) {
		DeathRig r;
		r.Kill(DeathRig::Unit(1, b[0], b[1], b[2]));
		const float legacy = (b[0] + b[1] + b[2]) * (333.0f / 1000.0f);
		const int lo = static_cast<int>(std::floor((3.0f / 4.0f) * legacy * 2)) + 1;
		const int hi = static_cast<int>(std::floor((3.0f / 4.0f) * legacy * 4)) + 1;
		const int hits = r.Spawned("H1");
		KT1_CHECK_MSG(hits >= lo && hits <= hi, "box " + std::to_string(b[0]) + " " + std::to_string(b[1]) + " "
			+ std::to_string(b[2]) + ": " + std::to_string(hits) + " hits, want " + std::to_string(lo) + ".." + std::to_string(hi));
		KT1_CHECK_EQ(r.Spawned("S1") + r.Spawned("S2") + r.Spawned("S3"), 1);
		KT1_CHECK(!r.out.spawns.empty() && r.out.spawns.back().effect != r.out.spawns.front().effect);   // the base set last
	}
}

// Original: pack structure_timed_threshold_legacy_xz = 1.0 (DTH-07); the legacy XZ radius is (x + z) x 0.5,
// defaultexplosions.lua:130-133 (GetAverageBoundingXZRadius).
KT1_RATE_CASE("WVFX-DTH-001-J", "a structure below the threshold makes the base set only") {
	const float boxes[][3] = {{0.75f, 1.0f, 0.75f}, {1.5f, 1.0f, 0.25f}};   // the second: mean 0.875, larger side 1.5
	for (const auto& b: boxes) {
		DeathRig r;
		r.Kill(DeathRig::Unit(1, b[0], b[1], b[2]));
		KT1_CHECK_EQ(r.Spawned("H1"), 0);
		KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
		KT1_CHECK_EQ(r.Spawned("S1"), 1);
	}
}

// Original: pack [air_crash] kill_in_air (DTH-10) and [death_sequence] air (no wait); full effects come at first touch,
// which is a later death of the engine's and no part of this case.
KT1_RATE_CASE("WVFX-DTH-001-K", "an aircraft killed in flight makes one H2 explosion at the kill and nothing else") {
	DeathRig r;
	OnUnitDestroyed(r.Env(START), {7, DeathRig::Unit(0, 2.0f, 1.0f, 2.0f, 200.0f)});
	r.Step(START);
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK_EQ(r.Spawned("H2"), 1);
	for (int step = START + 1; step < START + 10 * Rate::Every(1.0f); ++step)
		r.Step(step);
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
}

// Original: lua/sim/Unit.lua:1899-1941 (SinkDestructionEffects: damage emitters cleared; rounds i = 0, 0.3, 0.6, 0.9; a
// round makes its effects, then waits i + random(0.4, 1.0) seconds).
KT1_RATE_CASE("WVFX-DTH-001-M", "a ship sinks: four rounds of effects at the original's gaps, damage emitters cleared") {
	DeathRig r;
	r.world.ground = -400.0f;
	UnitNow ship = DeathRig::Unit(2, 4.0f, 1.0f, 4.0f, 0.0f);
	ship.health = 20.0f;
	r.world.units[7] = ship;
	OnUnitDamaged(r.Env(START - 1), {7, -1, -1, 80.0f, false});
	KT1_CHECK(r.state.damaged.Has(7));
	OnUnitDestroyed(r.Env(START), {7, ship});
	r.world.units.erase(7);
	KT1_CHECK(!r.state.damaged.Has(7));
	// the sink effects are those queued with a set of [sinking]; a round may queue two (burst and bubbles)
	std::vector<int32_t> rounds;
	for (const auto& p: r.state.pending) {
		const std::string& set = r.defs.death.sets[p.set];
		if ((set == "H2" || set == "K1" || set == "K3" || set == "K2") && (rounds.empty() || rounds.back() != p.at))
			rounds.push_back(p.at);
	}
	KT1_CHECK_EQ(rounds.size(), size_t(4));
	const float draw = r.world.draw;
	const float wait = (4.0f / 10.0f) + draw * (6.0f / 10.0f);
	for (size_t i = 0; i + 1 < rounds.size(); ++i) {
		const int want = Rate::Steps(static_cast<float>(i) * (3.0f / 10.0f) + wait);
		const int got = rounds[i + 1] - rounds[i];
		KT1_CHECK_MSG(std::abs(got - want) <= 1, "gap after round " + std::to_string(i) + ": " + std::to_string(got)
			+ " steps, want " + std::to_string(want));
	}
}

// Original: pack [damage_states] and [damage_counts] (DTH-06); lua/sim/Unit.lua:1444-1487 (ManageDamageEffects: a set
// per emitter when health falls through a threshold, destroyed when it rises again). The emitter scale is not observable
// here: the DeathSet event carries none.
KT1_RATE_CASE("WVFX-DTH-001-O", "emitters at each threshold by the unit's volume, none after healing") {
	const struct { float sx, sy, sz; int count; } units[] = {{2, 2, 2, 1}, {4, 2, 2, 2}, {4, 3, 2, 3}};
	for (const auto& u: units) {
		DeathRig r;
		UnitNow now = DeathRig::Unit(0, u.sx, u.sy, u.sz);
		const int window = Rate::Every(r.config.death.scan_s);
		int step = 0;
		const auto at = [&](float health) {
			now.health = health;
			r.world.units[7] = now;
			OnUnitDamaged(r.Env(step), {7, -1, -1, 1.0f, false});
			r.out.spawns.clear();
			for (const int end = step + window; step < end; ++step)
				r.Step(step);
		};
		at(70.0f);
		KT1_CHECK_EQ(r.Spawned("D1"), u.count);
		KT1_CHECK_EQ(r.Spawned("D3") + r.Spawned("D5"), 0);
		at(45.0f);
		KT1_CHECK_EQ(r.Spawned("D3"), u.count);
		at(20.0f);
		KT1_CHECK_EQ(r.Spawned("D5"), u.count);
		now.health = 100.0f;
		r.world.units[7] = now;
		r.out.spawns.clear();
		for (const int end = step + 10 * Rate::Every(1.0f); step < end; ++step)
			r.Step(step);
		KT1_CHECK(r.out.spawns.empty());
	}
}

// Original: pack and requirement R14 (DTH-02): every death makes its effects; the scripts have no cap across units
// (lua/sim/Unit.lua:2007-2009, CreateDestructionEffects for each death thread).
KT1_RATE_CASE("WVFX-DTH-001-Q", "two hundred deaths at once: no death effect dropped") {
	DeathRig r;
	const int units = 200;
	for (int id = 0; id < units; ++id)
		OnUnitDestroyed(r.Env(START), {id % 64, DeathRig::Unit(0, 2.0f, 2.0f, 2.0f)});
	for (int step = START; step < START + 10 * Rate::Every(1.0f); ++step)
		r.Step(step);
	KT1_CHECK_EQ(r.Spawned("S1"), units);
}
