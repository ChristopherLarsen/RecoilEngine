/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000189: a ship or submarine that dies over water keeps making sinking effects while it goes down (Core/FxEvents/FxLogic).

#include "../KT1Test.h"

#include <string>
#include <vector>

#include "FxTestWorld.h"

using namespace KT1::Test::Fx;
using KT1::Core::Rate;

namespace {

// unit def 1: a structure; unit def 2: a mobile unit (the default kind)
UnitNow Boat(int32_t defId, float y, float height) {
	UnitNow u;
	u.pos = {100.0f, y, 100.0f};
	u.radius = 16.0f;
	u.height = height;
	u.health = 100.0f;
	u.maxHealth = 100.0f;
	u.box[0] = u.box[2] = 16.0f;    // two map units: the sink lasts eight seconds
	u.box[1] = height;
	u.defId = defId;
	u.team = 2;
	u.allyTeam = 1;
	return u;
}

void SinkData(Rig& r, bool sets = true) {
	r.defs.units.resize(4);
	r.defs.units[1] = {DeathKind::Structure, 0, false, false, 0.0f};
	DeathConfig& c = r.config.death;
	c.bound_xz_factor = 0.5f;
	c.tick_s = 0.2f;
	c.selection.push_back({"water", 0.0f, -1.0f, "W", "", 0.0f});
	c.sequence.push_back({"mobile", 1, 1});
	if (sets) {
		c.sink_above_set = "SA";
		c.sink_surface_set = "SS";
		c.sink_burst_set = "SB";
		c.sink_bubble_set = "SU";
	}
	r.defs.death = DeathPlan{};
	ResolveDeathPlan(c, r.defs.death);
	r.defs.deathSets.clear();
	for (size_t i = 0; i < r.defs.death.sets.size(); ++i) r.defs.deathSets.push_back(Ref(100 + static_cast<int>(i)));
}

int32_t Effect(const Rig& r, const char* name) {
	for (size_t i = 0; i < r.defs.death.sets.size(); ++i)
		if (r.defs.death.sets[i] == name) return 100 + static_cast<int32_t>(i);
	return -2;
}

// the effects of the sinking sets spawned so far, in order
std::vector<int32_t> Sunk(const Rig& r) {
	std::vector<int32_t> found;
	for (const EffectSpawn& s : r.out.spawns)
		for (const char* n : {"SA", "SS", "SB", "SU"})
			if (s.effect == Effect(r, n)) found.push_back(s.effect);
	return found;
}

void Run(Rig& r, int32_t from, float seconds) {
	const int32_t end = from + Rate::Steps(seconds);
	for (int32_t step = from; step <= end; ++step) StepFx(r.Env(step));
}

} // namespace

KT1_RATE_CASE("FXSINK-ROUNDS", "a ship that dies on water makes four rounds of effects, deeper ones as it goes down") {
	Rig r;
	r.world.ground = -100.0f;
	r.world.draw = 0.0f;                       // the waits at their shortest, the places at the bottom of the hull
	SinkData(r);
	r.Init();
	r.world.units[7] = Boat(2, 0.0f, 48.0f);
	OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
	Run(r, 11, 0.5f);
	// PARITY: lua/sim/Unit.lua (gamedata lua.nx2) 1907-1940: a round, then a wait of i + 0.4..1.0 s (1937-1938), i = 0, 0.3, 0.6, 0.9 (1939):
	// at 0, 0.4, 1.1 and 2.1 s with the shortest waits; bubbles only more than one unit down (1927), so in the last round alone
	KT1_CHECK_EQ(Sunk(r).size(), size_t(2));    // the first at once, the second 0.4 s in: just under the surface
	Run(r, 11 + Rate::Steps(0.5f), 10.0f);
	const std::vector<int32_t> want = {Effect(r, "SS"), Effect(r, "SS"), Effect(r, "SS"), Effect(r, "SB"), Effect(r, "SU")};
	KT1_CHECK(Sunk(r) == want);
	for (const EffectSpawn& s : r.out.spawns)
		if (s.effect == Effect(r, "SU")) KT1_CHECK(s.pos.y < -8.0f);     // the bubbles are made under water
}

KT1_RATE_CASE("FXSINK-DIVED", "a boat that dies under water bursts and bubbles, and washes nothing up at the surface") {
	Rig r;
	r.world.ground = -100.0f;
	r.world.draw = 0.9f;                       // places high in the hull, less than one unit under the water
	SinkData(r);
	r.config.death.selection.push_back({"sub", 0.0f, -1.0f, "W", "", 0.0f});
	r.Init();
	r.world.units[7] = Boat(2, -12.0f, 6.8f);   // the T1 Arachnid submarine: 1.5 units down, 0.85 tall
	OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
	Run(r, 11, 12.0f);
	const auto sunk = Sunk(r);
	KT1_CHECK(!sunk.empty());
	for (int32_t e : sunk) KT1_CHECK(e == Effect(r, "SB") || e == Effect(r, "SU"));
}

KT1_RATE_CASE("FXSINK-ABOVE", "a place of the hull still above the water makes the surface pop") {
	Rig r;
	r.world.ground = -100.0f;
	r.world.draw = 0.5f;
	SinkData(r);
	r.Init();
	r.world.units[7] = Boat(2, 0.0f, 96.0f);
	OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
	Run(r, 11, 1.0f);
	const auto sunk = Sunk(r);   // KT1_CHECK_EQ keeps a reference to what it is given
	KT1_CHECK(!sunk.empty());
	if (sunk.empty()) return;      // the case is red; there is no first entry to read
	KT1_CHECK_EQ(sunk[0], Effect(r, "SA"));
}

KT1_RATE_CASE("FXSINK-NONE", "land, a water structure and an empty set list make no sinking effects") {
	for (int variant = 0; variant < 3; ++variant) {
		Rig r;
		r.world.ground = variant == 0 ? 10.0f : -100.0f;
		r.world.draw = 0.0f;
		SinkData(r, variant != 2);
		r.Init();
		r.world.units[7] = Boat(variant == 1 ? 1 : 2, variant == 0 ? 12.0f : 0.0f, 48.0f);
		OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
		Run(r, 11, 12.0f);
		KT1_CHECK(Sunk(r).empty());
	}
}

KT1_RATE_CASE("FXSINK-FLOOR", "the sinking ends where the hull reaches the sea floor") {
	Rig r;
	// PARITY: lua/sim/Unit.lua 1972-1973, 2026 and 2047: at the sea floor the unit is destroyed, and its effect thread with it.
	r.world.ground = -3.0f;                    // 2.4 elmos down at the second round (0.4 s), 6.6 at the third (1.1 s), under the floor
	r.world.draw = 0.0f;
	SinkData(r);
	r.Init();
	r.world.units[7] = Boat(2, 0.0f, 48.0f);
	OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
	Run(r, 11, 12.0f);
	KT1_CHECK_EQ(Sunk(r).size(), size_t(2));
}

KT1_RATE_CASE("FXSINK-SCALE", "a round's size number is the hull's volume over 20, clamped, times a random half to all of it") {
	Rig r;
	r.world.ground = -100.0f;
	r.world.draw = 0.0f;
	SinkData(r);
	r.config.death.sink_scale_per_volume = 0.05f;
	r.Init();
	r.world.units[7] = Boat(2, 0.0f, 48.0f);                     // 2 x 6 x 2 = 24 map units cubed: 1.2
	OnUnitDestroyed(r.Env(10), {7, r.world.units[7]});
	Run(r, 10, 1.0f);
	KT1_CHECK(!r.out.spawns.empty());
	for (const EffectSpawn& s : r.out.spawns)
		if (s.effect == Effect(r, "SS")) KT1_CHECK(s.length > 0.59f && s.length < 0.61f);
}
