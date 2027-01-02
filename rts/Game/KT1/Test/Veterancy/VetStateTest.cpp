/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Veterancy/VetState.h (step S26), engine-free: unit_veterancy.lua as the Lua has it. Fixture values are invented
// (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Veterancy/VetState.h"
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Test/TestIdent.h"

#include <cmath>
#include <map>
#include <utility>
#include <vector>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::Veterancy;

namespace {

constexpr int32_t TANK = 0, BOAT = 1, CMD = 2, WALL = 3, HEAVY = 4;   // unit defs

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	bool dead = false, building = false;
	float progress = 1;
	int32_t carrier = NONE;
	std::vector<int32_t> cargo;
};

struct FakeWorld : VetWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, VetMark> params;
	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b || (a <= 1 && b <= 1); }   // teams 0 and 1 allied
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool BeingBuilt(int32_t u, float& p) override { if (!units.count(u) || !units[u].building) return false; p = units[u].progress; return true; }
	int32_t Carrier(int32_t u) override { return units.count(u) ? units[u].carrier : NONE; }
	void Cargo(int32_t t, std::vector<int32_t>& out) override { if (units.count(t)) out = units[t].cargo; }
	void SetMaxHealth(int32_t u, float m) override { units[u].maxHp = m; }
	void SetHealth(int32_t u, float h) override { units[u].hp = h; }
	void WriteParams(int32_t u, const VetMark& m) override { params[u] = m; }
	void Show(const VetLevelUp&) override {}
};

VetDefs Defs() {
	VetDefs d;
	d.units.resize(5);
	d.units[TANK] = {"T1-LAND-TANK-X", VetClass::T1, 1, -1, false, false, true, 100, 100};
	d.units[BOAT] = {"T1-NAV-BOAT-X", VetClass::T1, 1, -1, false, true, true, 200, 300};
	d.units[CMD] = {"HUM-CMD", VetClass::Command, 0, -1, true, false, true, 2000, 3000};
	d.units[WALL] = {"T1-WALL-X", VetClass::T1, 1, -1, false, false, false, 50, 1000};    // unarmed: no experience
	d.units[HEAVY] = {"T2-LAND-HEAVY-X", VetClass::T2, 2, 0.5f, false, false, true, 400, 800};   // its own factor
	return d;
}

VetConfig Config() {
	VetConfig c;
	c.max_level = 3;
	c.health_step = 0.1f;
	c.heal_factor = 0.2f;
	c.factor_tier = {2.0f, 3.0f, -1, -1};
	c.factor_default = 1.5f;
	c.regen_rows = {{"t1", {{1}, {2}, {3}}}, {"t2", {{10}, {20}}}, {"t3_and_command", {{5}}}};
	c.command_vet_mass = {{"default", {{100}, {200}}}};
	c.lost_share = "drop";
	return c;
}

struct Fixture {
	explicit Fixture(int sps = 30) : config(Config()), defs(Defs()), cx{config, nullptr, defs, sps} { state.Init(64); }
	void Add(int32_t id, int32_t def, int32_t team) { FakeUnit u; u.def = def; u.team = team; u.hp = u.maxHp = defs.units[def].health; world.units[id] = u; }
	VetConfig config;
	VetDefs defs;
	VetContext cx;
	VetState state;
	FakeWorld world;
};

int Level(const Fixture& f, int32_t u) { const auto s = f.state.units.index.SlotOf(u); return s < 0 ? 0 : f.state.level[s]; }
float Xp(const Fixture& f, int32_t u) { const auto s = f.state.units.index.SlotOf(u); return s < 0 ? 0 : f.state.xp[s]; }

} // namespace

KT1_CASE("VET-001-R3", "thresholds are level x factor x own mass; the factor: own data, by code, by class, by tier, else the default") {
	Fixture f;
	float t = 0;
	KT1_CHECK(Threshold(f.cx, TANK, 1, t)); KT1_CHECK_EQ(t, 200.0f);          // tier 1: 2.0 x 100
	KT1_CHECK(Threshold(f.cx, HEAVY, 2, t)); KT1_CHECK_EQ(t, 400.0f);         // own factor 0.5 x 400 x 2
	KT1_CHECK(!Threshold(f.cx, TANK, 4, t));                                    // above max_level
	f.config.factor_of = {{"T1-LAND-TANK-X", 4.0f}};
	KT1_CHECK_EQ(Factor(f.cx, TANK), 4.0f);
	f.config.factor_of.clear();
	f.config.factor_class = {{"t1", 6.0f}};
	KT1_CHECK_EQ(Factor(f.cx, TANK), 6.0f);
	KT1_CHECK_EQ(ClassFactor(f.cx, VetClass::T1), 6.0f);
	KT1_CHECK_EQ(ClassFactor(f.cx, VetClass::T2), 0.0f);
	f.config.factor_class.clear();
	f.defs.units[TANK].tier = 3;                                                 // tier 3 unset: the default
	KT1_CHECK_EQ(Factor(f.cx, TANK), 1.5f);
}

KT1_CASE("VET-001-TIER", "the unit's own tier picks its class, its code's digit only without one") {
	KT1_CHECK_EQ(TierOf(1, Is("T2-NAV-SUB")), 1.0f);
	KT1_CHECK_EQ(TierOf(-1, Is("T2-NAV-SUB")), 2.0f);
	KT1_CHECK_EQ(TierOf(3, Is("T3-LAND-AA", Race::Arachnid)), 3.0f);
	KT1_CHECK_EQ(TierOf(-1, {}), -1.0f);
}

KT1_CASE("VET-003-R2", "a command unit's thresholds add up its list; past the list there is no level") {
	Fixture f;
	float t = 0;
	KT1_CHECK(Threshold(f.cx, CMD, 1, t)); KT1_CHECK_EQ(t, 100.0f);
	KT1_CHECK(Threshold(f.cx, CMD, 2, t)); KT1_CHECK_EQ(t, 300.0f);
	KT1_CHECK(!Threshold(f.cx, CMD, 3, t));
}

KT1_CASE("VET-002-R1-R5", "a credit is capped at the band and gives one level at most; the level raises max health, heals a share and sets regeneration") {
	Fixture f;
	f.Add(1, TANK, 0);
	f.world.units[1].hp = 50;
	Credit(f.state, f.cx, 1, 1000, f.world);                                     // capped at 200: level 1 only
	KT1_CHECK_EQ(Level(f, 1), 1);
	KT1_CHECK_EQ(Xp(f, 1), 200.0f);
	KT1_CHECK(std::fabs(f.world.units[1].maxHp - 110.0f) < 1e-4f);               // R3: base x (1 + 0.1)
	KT1_CHECK(std::fabs(f.world.units[1].hp - 70.0f) < 1e-4f);                   // R4: + 0.2 x base
	KT1_CHECK_EQ(f.world.params[1].level, 1);
	KT1_CHECK_EQ(f.world.params[1].prev, 200.0f);
	KT1_CHECK_EQ(f.world.params[1].next, 400.0f);
	KT1_CHECK_EQ(f.world.params[1].regen, 1.0f);                                 // R5: t1 row
	Credit(f.state, f.cx, 1, 150, f.world);
	KT1_CHECK_EQ(Level(f, 1), 1);
	KT1_CHECK_EQ(Xp(f, 1), 350.0f);
	f.Add(2, BOAT, 0);
	Credit(f.state, f.cx, 2, 400, f.world);
	KT1_CHECK_EQ(f.world.params[2].regen, 10.0f);                                // naval: one row up (t2)
	f.Add(3, WALL, 0);
	Credit(f.state, f.cx, 3, 1000, f.world);
	KT1_CHECK_EQ(Xp(f, 3), 0.0f);                                                // VET-001 R5: cannot gain
	for (int i = 0; i < 5; ++i) Credit(f.state, f.cx, 1, 1000, f.world);
	KT1_CHECK_EQ(Level(f, 1), 3);                                                // max_level
	KT1_CHECK_EQ(f.world.params[1].next, 0.0f);
}

KT1_CASE("VET-HEAL-BASE", "a level-up heals a share of the def's max health, not of a base raised by upgrades (parity)") {
	Fixture f;
	f.Add(1, TANK, 0);                                                           // def health 100
	SetBase(f.state, f.cx, 1, 200, f.world);                                     // an upgrade raised the base
	f.world.units[1].maxHp = 200;
	f.world.units[1].hp = 50;
	Credit(f.state, f.cx, 1, 200, f.world);
	KT1_CHECK_EQ(Level(f, 1), 1);
	KT1_CHECK(std::fabs(f.world.units[1].maxHp - 220.0f) < 1e-3f);               // the step scales the live max
	KT1_CHECK(std::fabs(f.world.units[1].hp - 70.0f) < 1e-3f);                   // + 0.2 x 100, not 0.2 x 200
}

KT1_CASE("VET-002-E-F", "a kill's credit is at most one level's width, counted from where the unit stands: 90 + 500 gives 190, then 20 gives 210") {
	Fixture f;
	f.defs.units[HEAVY].ownFactor = 0.25f;                                        // 0.25 x 400: thresholds 100, 200, 300
	f.Add(1, HEAVY, 0);
	Credit(f.state, f.cx, 1, 90, f.world);
	KT1_CHECK_EQ(Level(f, 1), 0);
	KT1_CHECK_EQ(Xp(f, 1), 90.0f);
	Credit(f.state, f.cx, 1, 500, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 190.0f);                                              // E: + 100, not up to the threshold and not + 500
	KT1_CHECK_EQ(Level(f, 1), 1);
	Credit(f.state, f.cx, 1, 20, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 210.0f);                                              // F
	KT1_CHECK_EQ(Level(f, 1), 2);
}

KT1_CASE("VET-003-C-E", "a command unit credited kill by kill: 480 is level 0, 500 is level 1, 1000 is still level 1, 1400 is level 2") {
	Fixture f;
	f.config.command_vet_mass = {{"default", {{500}, {900}}}};
	f.Add(1, CMD, 0);
	Credit(f.state, f.cx, 1, 480, f.world);
	KT1_CHECK_EQ(Level(f, 1), 0);                                                // C
	Credit(f.state, f.cx, 1, 20, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 500.0f);
	KT1_CHECK_EQ(Level(f, 1), 1);                                                // D
	Credit(f.state, f.cx, 1, 500, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 1000.0f);
	KT1_CHECK_EQ(Level(f, 1), 1);                                                // E
	Credit(f.state, f.cx, 1, 400, f.world);
	KT1_CHECK_EQ(Level(f, 1), 2);                                                // 500 + 900
}

KT1_CASE("VET-003-R1", "a kill is shared by damage dealt; allies and self do not count; a dead attacker's share is dropped, or redistributed") {
	Fixture f;
	f.Add(1, TANK, 2); f.Add(2, TANK, 2); f.Add(3, TANK, 3);
	f.Add(9, HEAVY, 0);                                                          // victim, mass 400
	VetUnitDamaged(f.state, {9, 0, 1, 2, 30, false}, f.world);
	VetUnitDamaged(f.state, {9, 0, 2, 2, 10, false}, f.world);
	VetUnitDamaged(f.state, {9, 0, 3, 3, 1000, false}, f.world);                 // clamped to max health 800
	VetUnitDamaged(f.state, {9, 0, 4, 1, 50, false}, f.world);                   // allied team: ignored
	VetUnitDamaged(f.state, {9, 0, 1, 2, 5, true}, f.world);                     // paralyzer: ignored
	const auto v = f.state.units.index.SlotOf(9);
	KT1_CHECK_EQ(f.state.dealtSum[v], 840.0f);
	KT1_CHECK_EQ(static_cast<int>(f.state.dealt[v].size()), 3);
	f.world.units.erase(3);                                                      // gone: its share is lost (drop)
	VetUnitDestroyed(f.state, f.cx, {9, HEAVY, 0, 1, 2}, 10, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - 400.0f * 30 / 840) < 1e-3f);
	KT1_CHECK(std::fabs(Xp(f, 2) - 400.0f * 10 / 840) < 1e-3f);
	KT1_CHECK(f.state.units.index.SlotOf(9) < 0);
	Fixture g;
	g.config.lost_share = "redistribute";
	g.Add(1, TANK, 2); g.Add(2, TANK, 2); g.Add(9, HEAVY, 0);
	VetUnitDamaged(g.state, {9, 0, 1, 2, 30, false}, g.world);
	VetUnitDamaged(g.state, {9, 0, 2, 2, 10, false}, g.world);
	VetUnitDestroyed(g.state, g.cx, {9, HEAVY, 0, 2, 2}, 10, g.world);
	KT1_CHECK(std::fabs(Xp(g, 1) - 200.0f) < 1e-3f);                             // 400 x 30 / 40 = 300, capped at the band 200
	KT1_CHECK_EQ(Level(g, 1), 1);
	KT1_CHECK(std::fabs(Xp(g, 2) - 100.0f) < 1e-3f);
	Fixture h;                                                                    // an unfinished victim pays its built share
	h.Add(1, TANK, 2); h.Add(9, TANK, 0);
	h.world.units[9].building = true; h.world.units[9].progress = 0.25f;
	VetUnitDamaged(h.state, {9, 0, 1, 2, 10, false}, h.world);
	VetUnitDestroyed(h.state, h.cx, {9, TANK, 0, 1, 2}, 10, h.world);
	KT1_CHECK_EQ(Xp(h, 1), 25.0f);                                               // VET-001 R1: built share of the mass
}

KT1_CASE("VET-NO-DAMAGE-KILL", "a kill with no damage on record pays nobody, the killer included (parity)") {
	Fixture f;
	f.Add(1, TANK, 2); f.Add(9, HEAVY, 0);
	VetUnitDestroyed(f.state, f.cx, {9, HEAVY, 0, 1, 2}, 10, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 0.0f);
	Fixture g;
	g.Add(2, TANK, 2); g.Add(9, HEAVY, 0);
	PayKill(g.state, g.cx, 9, 0, 2, 60.0f, g.world);
	KT1_CHECK_EQ(Xp(g, 2), 0.0f);
}

KT1_CASE("VET-ALLY-TRANSFER", "a damager allied by payment is still paid; a transferred unit's damage records do not carry (parity)") {
	Fixture f;
	f.Add(1, TANK, 2); f.Add(5, TANK, 2); f.Add(9, TANK, 0);                     // victim, mass 100
	VetUnitDamaged(f.state, {9, 0, 1, 2, 10, false}, f.world);
	VetUnitDamaged(f.state, {9, 0, 5, 2, 10, false}, f.world);
	f.world.units[1].team = 1;                                                   // the damager now sits on a team allied with the victim's
	VetUnitDestroyed(f.state, f.cx, {9, TANK, 0, 5, 2}, 10, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 50.0f);                                               // enemy at the hit: still paid
	KT1_CHECK_EQ(Xp(f, 5), 50.0f);
	Fixture g;
	g.Add(1, TANK, 2); g.Add(9, TANK, 3);
	VetUnitDamaged(g.state, {9, 3, 1, 2, 10, false}, g.world);
	g.world.units[1].team = 4;                                                   // the damager is given away, still an enemy of 3
	VetUnitGiven(g.state, g.cx, 1, g.world);
	VetUnitDestroyed(g.state, g.cx, {9, TANK, 3, 1, 4}, 10, g.world);
	KT1_CHECK_EQ(Xp(g, 1), 0.0f);                                                // its record went with the old unit
	Fixture h;
	h.Add(1, TANK, 2); h.Add(2, TANK, 2); h.Add(9, TANK, 3);
	VetUnitDamaged(h.state, {9, 3, 1, 2, 10, false}, h.world);
	h.world.units[9].team = 4;                                                   // the victim is given away
	VetUnitGiven(h.state, h.cx, 9, h.world);
	VetUnitDamaged(h.state, {9, 4, 2, 2, 10, false}, h.world);
	VetUnitDestroyed(h.state, h.cx, {9, TANK, 4, 2, 2}, 10, h.world);
	KT1_CHECK_EQ(Xp(h, 1), 0.0f);
	KT1_CHECK_EQ(Xp(h, 2), 100.0f);                                              // only the record after the transfer
}

KT1_CASE("VET-CRASH-SHARE", "DS-000021: an aircraft killed in flight pays by damage dealt, killing shot included, not all to the killer") {
	Fixture f;
	f.Add(1, TANK, 2); f.Add(2, TANK, 2); f.Add(9, HEAVY, 0);                     // victim, mass 400
	VetUnitDamaged(f.state, {9, 0, 1, 2, 200, false}, f.world);
	VetUnitDamaged(f.state, {9, 0, 2, 2, 100, false}, f.world);                  // the lethal hit
	PayKill(f.state, f.cx, 9, 0, 2, 60.0f, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - 40.0f) < 1e-3f);
	KT1_CHECK(std::fabs(Xp(f, 2) - 20.0f) < 1e-3f);
	VetUnitDestroyed(f.state, f.cx, {9, HEAVY, 0, NONE, NONE}, 20, f.world);     // crash contact: no attacker, no second pay
	KT1_CHECK(std::fabs(Xp(f, 1) - 40.0f) < 1e-3f);
	Fixture g;                                                                    // control: a lone damager takes it all
	g.Add(2, TANK, 2); g.Add(9, HEAVY, 0);
	VetUnitDamaged(g.state, {9, 0, 2, 2, 100, false}, g.world);
	PayKill(g.state, g.cx, 9, 0, 2, 60.0f, g.world);
	KT1_CHECK(std::fabs(Xp(g, 2) - 60.0f) < 1e-3f);
}

KT1_CASE("VET-NONENEMY-DEATH", "DS-000180: a unit that dies to itself, a friend or the terrain pays its enemy damagers; a removed one does not") {
	const auto die = [&testCase](int32_t attacker, int32_t attackerTeam, bool removed, bool damaged) {
		Fixture f;
		f.Add(1, TANK, 2); f.Add(2, TANK, 2); f.Add(3, TANK, 1); f.Add(9, TANK, 0);   // 3: an ally of the victim
		if (damaged) {
			VetUnitDamaged(f.state, {9, 0, 1, 2, 40, false}, f.world);
			VetUnitDamaged(f.state, {9, 0, 2, 2, 10, false}, f.world);
			VetUnitDamaged(f.state, {9, 0, 3, 1, 50, false}, f.world);                 // friendly fire is not on record
		}
		VetUnitDestroyed(f.state, f.cx, {9, TANK, 0, attacker, attackerTeam, removed}, 10, f.world);
		KT1_CHECK_EQ(Xp(f, 3), 0.0f);
		return std::pair<float, float>(Xp(f, 1), Xp(f, 2));
	};
	const auto pays = [](std::pair<float, float> got, float a, float b) {
		return std::fabs(got.first - a) < 1e-3f && std::fabs(got.second - b) < 1e-3f;
	};
	KT1_CHECK(pays(die(NONE, NONE, false, true), 80, 20));                       // terrain, or the engine's self-destruct
	KT1_CHECK(pays(die(9, 0, false, true), 80, 20));                             // itself
	KT1_CHECK(pays(die(3, 1, false, true), 80, 20));                             // a friend's last shot
	KT1_CHECK(pays(die(1, 2, false, true), 80, 20));                             // control: an enemy's
	KT1_CHECK(pays(die(NONE, NONE, false, false), 0, 0));                        // never hit by an enemy
	KT1_CHECK(pays(die(NONE, NONE, true, true), 0, 0));                          // reclaimed, upgraded, cancelled
}

KT1_CASE("VET-NONENEMY-CARGO", "DS-000180: a transport that dies without an enemy killer pays its cargo's worth to its own damagers, once") {
	Fixture f;
	f.Add(1, HEAVY, 2);
	f.defs.units[HEAVY].mass = 100000;                                           // a large band
	f.Add(5, TANK, 0); f.Add(6, TANK, 0);
	f.world.units[5].cargo = {6};
	VetUnitDamaged(f.state, {5, 0, 1, 2, 10, false}, f.world);
	CreditCargo(f.state, f.cx, 5, 0, NONE, NONE, 20, f.world);                   // its fall starts
	KT1_CHECK(std::fabs(Xp(f, 1) - 100.0f) < 1e-3f);
	VetUnitDestroyed(f.state, f.cx, {5, TANK, 0, NONE, NONE}, 20, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - 200.0f) < 1e-3f);                             // itself; the cargo not again
}

KT1_CASE("VET-REMOVED", "DS-000180: which of the engine's no-wreck deaths are removals and which are kills") {
	using KT1::Core::Lifecycle::RemovedNotKilled;
	constexpr int SPENT = -9, SELFD = -10, LUA = -21, WEAPON = 12;               // DESIGN: the engine's codes, as Unit.cpp passes them
	KT1_CHECK(RemovedNotKilled(true, LUA, SPENT, SELFD));
	KT1_CHECK(RemovedNotKilled(true, 0, SPENT, SELFD));
	KT1_CHECK(!RemovedNotKilled(false, LUA, SPENT, SELFD));
	KT1_CHECK(!RemovedNotKilled(true, SPENT, SPENT, SELFD));
	KT1_CHECK(!RemovedNotKilled(true, SELFD, SPENT, SELFD));
	KT1_CHECK(!RemovedNotKilled(true, WEAPON, SPENT, SELFD));
}

KT1_CASE("VET-SHARE-DYING", "a dead attacker awaiting removal no longer takes a redistributed share") {
	Fixture f;
	f.config.lost_share = "redistribute";
	f.Add(1, TANK, 2); f.Add(2, TANK, 2); f.Add(9, TANK, 0);
	VetUnitDamaged(f.state, {9, 0, 1, 2, 10, false}, f.world);
	VetUnitDamaged(f.state, {9, 0, 2, 2, 10, false}, f.world);
	f.world.units[2].dead = true;
	VetUnitDestroyed(f.state, f.cx, {9, TANK, 0, 1, 2}, 10, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 100.0f);
	KT1_CHECK_EQ(Xp(f, 2), 0.0f);
	Credit(f.state, f.cx, 1, -50, f.world);
	KT1_CHECK_EQ(Xp(f, 1), 100.0f);
}

KT1_CASE("VET-ASSIGN", "direct assignments apply and remove level bonuses once without healing") {
	Fixture f;
	f.Add(1, TANK, 2);
	f.world.units[1].hp = 57;
	Assign(f.state, f.cx, 1, false, 0, 2, f.world);
	KT1_CHECK_EQ(f.world.params[1].level, 2);
	KT1_CHECK_EQ(f.world.params[1].regen, 2.0f);
	KT1_CHECK(std::fabs(f.world.units[1].maxHp - 120) < 1e-4f);
	Assign(f.state, f.cx, 1, true, 450, 2, f.world);
	KT1_CHECK_EQ(f.world.params[1].xp, 450.0f);
	KT1_CHECK(std::fabs(f.world.units[1].maxHp - 120) < 1e-4f);
	KT1_CHECK_EQ(f.world.units[1].hp, 57.0f);
	Assign(f.state, f.cx, 1, false, 0, -1, f.world);
	KT1_CHECK_EQ(Level(f, 1), 0);
	KT1_CHECK_EQ(f.world.units[1].maxHp, 100.0f);
	KT1_CHECK_EQ(f.world.params[1].regen, 0.0f);
	Assign(f.state, f.cx, 1, true, 600, 99, f.world);
	KT1_CHECK_EQ(Level(f, 1), f.config.max_level);
	KT1_CHECK_EQ(f.world.params[1].regen, 3.0f);
}

KT1_CASE("VET-ELIGIBILITY", "any weapon slot but a shield qualifies for experience, as in the original (interceptors and pointers too)") {
	KT1_CHECK(CountsForVeterancy(false));
	KT1_CHECK(!CountsForVeterancy(true));
}

KT1_CASE("VET-FACTORY-DEATH", "02-079/091: credit the unfinished job once while linked and spare a finished unit awaiting rollout") {
	Fixture f;
	f.Add(1, HEAVY, 2);
	f.Add(5, TANK, 0);
	f.Add(6, TANK, 0);
	f.world.units[6].building = true;
	f.world.units[6].hp = 40;
	VetUnitDamaged(f.state, {5, 0, 1, 2, 100, false}, f.world);                 // the factory's damage on record (parity: no record, no pay)
	struct Job { bool beingBuilt, isDead; } job{true, false};
	Job* current = &job;
	const auto settle = [&] {
		return KT1::Core::Lifecycle::DetachFailedJob(current, [&] {
			if (current) f.world.units[5].cargo = {6};
			CreditCargo(f.state, f.cx, 5, 0, 1, 2, 20, f.world);
			f.world.units[5].cargo.clear();
		});
	};
	KT1_CHECK(settle() == &job && current == nullptr);
	KT1_CHECK(Xp(f, 1) == 40 && settle() == nullptr);
	VetUnitDestroyed(f.state, f.cx, {6, TANK, 0, NONE, NONE}, 20, f.world);
	VetUnitDestroyed(f.state, f.cx, {5, TANK, 0, 1, 2}, 20, f.world);
	KT1_CHECK(Xp(f, 1) == 140);
	job.beingBuilt = false;
	current = &job;
	KT1_CHECK(settle() == nullptr && current == nullptr && Xp(f, 1) == 140);
}

KT1_CASE("ORD-014-R5", "a transport killed by an enemy pays its live cargo's shares; cargo killed with its transport pays through it once") {
	Fixture f;
	f.Add(1, HEAVY, 2);                                                          // killer, band 200 x ... large
	f.defs.units[HEAVY].mass = 100000;
	f.Add(5, TANK, 0); f.Add(6, TANK, 0); f.Add(7, TANK, 0);
	f.world.units[5].cargo = {6, 7};
	f.world.units[6].hp = 50;                                                    // half health: half its mass
	f.world.units[7].carrier = 5;
	f.world.units[7].hp = 100;
	VetUnitDamaged(f.state, {5, 0, 1, 2, 100, false}, f.world);                 // the killing hit on record
	// 7 dies first, killed with its transport (no enemy attacker): its share waits on 5
	VetUnitDestroyed(f.state, f.cx, {7, TANK, 0, NONE, NONE}, 20, f.world);
	f.world.units.erase(7);
	f.world.units[5].cargo = {6};
	VetUnitDestroyed(f.state, f.cx, {5, TANK, 0, 1, 2}, 20, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - (100.0f + 100.0f + 50.0f)) < 1e-3f);          // the transport, 7's share, 6's half
	VetUnitDestroyed(f.state, f.cx, {6, TANK, 0, NONE, NONE}, 20, f.world);      // 6 already paid this step
	KT1_CHECK(std::fabs(Xp(f, 1) - 250.0f) < 1e-3f);
}

KT1_CASE("ORD-014-R5-STORED", "a carrier's stored aircraft, reclaimed inside its lethal hit, pay their shares to the carrier's killer (TF-CARRIER-STORED-XP)") {
	Fixture f;
	f.Add(1, HEAVY, 2);                                                          // killer; a large band
	f.defs.units[HEAVY].mass = 100000;
	f.Add(5, TANK, 0);                                                           // carrier, cost 100
	f.Add(6, TANK, 0); f.Add(7, TANK, 0);                                        // stored aircraft
	SetCost(f.state, 6, 50); SetCost(f.state, 7, 50);
	VetUnitDamaged(f.state, {5, 0, 1, 2, 1000, false}, f.world);                 // the lethal hit, native UnitDamaged first
	for (int32_t a : {6, 7}) {                                                   // ord_cargo_death: RemoveStored, DestroyUnit(a, false, true)
		f.world.units[a].carrier = 5;                                            // GG.CargoDeath.Carrier: carrier[a]
		VetUnitDestroyed(f.state, f.cx, {a, TANK, 0, NONE, NONE}, 355, f.world);
		f.world.units.erase(a);
	}
	VetUnitDestroyed(f.state, f.cx, {5, TANK, 0, 1, 2}, 355, f.world);           // the carrier dies, killed by 1, same step
	KT1_CHECK(std::fabs(Xp(f, 1) - 200.0f) < 1e-3f);                             // 100 + 50 + 50
}

KT1_CASE("ORD-014-R5-STORED-NOTE", "backstop: a stored aircraft whose carrier is not answered at its death pays through the carrier's lethal-hit cargo note") {
	Fixture f;
	f.Add(1, HEAVY, 2);
	f.defs.units[HEAVY].mass = 100000;
	f.Add(5, TANK, 0); f.Add(6, TANK, 0); f.Add(7, TANK, 0);
	SetCost(f.state, 6, 50); SetCost(f.state, 7, 50);
	f.world.units[5].cargo = {6, 7};                                             // GG.SpcCargo.stored at the hit
	VetUnitDamaged(f.state, {5, 0, 1, 2, 1000, false}, f.world);
	VetNoteLethal(f.state, 5, 355, f.world);
	f.world.units[5].cargo.clear();
	for (int32_t a : {6, 7}) {                                                   // Carrier() answers NONE
		VetUnitDestroyed(f.state, f.cx, {a, TANK, 0, NONE, NONE}, 355, f.world);
		f.world.units.erase(a);
	}
	VetUnitDestroyed(f.state, f.cx, {5, TANK, 0, 1, 2}, 355, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - 200.0f) < 1e-3f);
	f.Add(8, TANK, 0);                                                           // a note from another step is not used
	SetCost(f.state, 8, 50);
	f.Add(9, TANK, 0);
	f.world.units[9].cargo = {8};
	VetUnitDamaged(f.state, {9, 0, 1, 2, 1000, false}, f.world);                 // only recorded damagers are paid (f0e4ca1ed5)
	VetNoteLethal(f.state, 9, 356, f.world);
	VetUnitDestroyed(f.state, f.cx, {8, TANK, 0, NONE, NONE}, 357, f.world);
	f.world.units.erase(8); f.world.units[9].cargo.clear();
	VetUnitDestroyed(f.state, f.cx, {9, TANK, 0, 1, 2}, 357, f.world);
	KT1_CHECK(std::fabs(Xp(f, 1) - 300.0f) < 1e-3f);                             // 9 only
}

KT1_CASE("VET-003-R3", "a unit given to another team keeps its experience and its level is worked out again") {
	Fixture f;
	f.Add(1, TANK, 0);
	Carry(f.state, 1, true, 450, 0);
	VetAllowTransfer(f.state, 1, true);
	KT1_CHECK_EQ(f.state.captureNow[f.state.units.index.SlotOf(1)], uint8_t{1});
	VetUnitGiven(f.state, f.cx, 1, f.world);
	KT1_CHECK_EQ(f.state.captureNow[f.state.units.index.SlotOf(1)], uint8_t{0});
	KT1_CHECK_EQ(Level(f, 1), 2);                                                // 200 and 400 reached, 600 not
	KT1_CHECK(std::fabs(f.world.units[1].maxHp - 120.0f) < 1e-4f);
	KT1_CHECK_EQ(f.world.units[1].hp, 100.0f);                                   // no heal on a rebuild
}

KT1_RATE_CASE("VET-002-R5-REGEN", "a level's regeneration adds its health a second, per step, up to the maximum") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, HEAVY, 0);                                                          // t2 row: 10 at level 1
	Credit(f.state, f.cx, 1, 200, f.world);
	KT1_CHECK_EQ(Level(f, 1), 1);
	f.world.units[1].hp = 100;
	RunRegen(f.state, f.cx, f.world);
	KT1_CHECK(std::fabs(f.world.units[1].hp - (100.0f + 10.0f / sps)) < 1e-4f);
	f.world.units[1].hp = f.world.units[1].maxHp - 0.01f;
	RunRegen(f.state, f.cx, f.world);
	KT1_CHECK_EQ(f.world.units[1].hp, f.world.units[1].maxHp);
	SetBase(f.state, f.cx, 1, 500, f.world);
	KT1_CHECK_EQ(f.state.baseMax[f.state.units.index.SlotOf(1)], 500.0f);
	VetUnitDestroyed(f.state, f.cx, {1, HEAVY, 0, NONE, NONE}, 1, f.world);
	KT1_CHECK(f.state.regenerating.Empty());
}

namespace {

// TF-CARRIER-STORED-XP: the live ids (run L12732, frame 355), a full-size table and 20 earlier units, so the
// dense-index swap moves the carrier's slot while its aircraft are removed. `layout`: 0 the carrier before the
// aircraft (units entered after both), 1 the carrier after them (units after it), 2 the carrier in the last slot.
void StoredLayout(KT1::Test::Case& testCase, int layout) {
	constexpr int32_t KILLER = 20070, CARRIER = 13931, A1 = 12027, A2 = 23150, STEP = 355;
	VetConfig config = Config();
	VetDefs defs = Defs();
	defs.units[HEAVY].mass = 100000;                                             // the killer: a large band
	VetContext cx{config, nullptr, defs, 30};
	VetState state;
	state.Init(32000);
	FakeWorld world;
	auto add = [&](int32_t id, int32_t def, int32_t team) {
		FakeUnit u; u.def = def; u.team = team; u.hp = u.maxHp = defs.units[def].health; world.units[id] = u;
	};
	add(KILLER, HEAVY, 2);
	add(CARRIER, TANK, 0); add(A1, TANK, 0); add(A2, TANK, 0);
	std::vector<int32_t> early;
	for (int32_t i = 0; i < 20; ++i) { early.push_back(100 + i * 37); add(early.back(), TANK, i % 2 == 0 ? 0 : 3); }
	// the killer's damage first, and the shared killers of other fights
	VetUnitDamaged(state, {early[0], 0, KILLER, 2, 10, false}, world);
	for (int32_t i = 1; i < 20; i += 2) VetUnitDamaged(state, {early[i - 1], 0, early[i], 3, 5, false}, world);
	auto enterCarrier = [&]() { SetCost(state, CARRIER, 100); };
	auto enterAir = [&]() { SetCost(state, A1, 50); SetCost(state, A2, 50); };
	auto filler = [&](int32_t base) { for (int32_t i = 0; i < 3; ++i) { add(base + i, TANK, 0); SetCost(state, base + i, 10); } };
	if (layout == 0) { enterCarrier(); enterAir(); filler(500); }
	else if (layout == 1) { enterAir(); enterCarrier(); filler(500); }
	else { filler(500); enterAir(); enterCarrier(); }
	if (layout == 2) KT1_CHECK_EQ(state.units.index.SlotOf(CARRIER), state.units.index.Size() - 1);
	world.units[CARRIER].hp = -900;                                              // the lethal hit: health below 0 at the listener
	VetUnitDamaged(state, {CARRIER, 0, KILLER, 2, 1000, false}, world);
	world.units[CARRIER].cargo = {A1, A2};                                       // GG.SpcCargo.stored at the hit
	VetNoteLethal(state, CARRIER, STEP, world);
	world.units[CARRIER].cargo.clear();
	float due = 0;
	for (int32_t a : {A1, A2}) {                                                 // ord_cargo_death inside the hit
		world.units[a].carrier = CARRIER;                                        // the hook answers the carrier
		VetUnitDestroyed(state, cx, {a, TANK, 0, NONE, NONE}, STEP, world);
		world.units.erase(a);
		due += 50;
		const auto cs = state.units.index.SlotOf(CARRIER);
		KT1_CHECK(cs != KT1::Core::DenseIndex::NONE);
		KT1_CHECK_EQ(state.cargoStep[cs], STEP);
		float sum = 0;
		for (float m : state.cargoDue[cs]) sum += m;
		KT1_CHECK_MSG(std::fabs(sum - due) < 1e-3f, "cargoDue on the carrier's slot after a removal");
		KT1_CHECK(state.units.index.SlotOf(a) == KT1::Core::DenseIndex::NONE);
	}
	world.units[CARRIER].dead = true;
	VetUnitDestroyed(state, cx, {CARRIER, TANK, 0, KILLER, 2}, STEP, world);
	const auto ks = state.units.index.SlotOf(KILLER);
	KT1_CHECK(ks != KT1::Core::DenseIndex::NONE);
	KT1_CHECK_MSG(std::fabs(state.xp[ks] - 200.0f) < 1e-3f, "the killer is paid 100 + 50 + 50");
}

} // namespace

KT1_CASE("ORD-014-R5-STORED-LAYOUT", "stored aircraft pay through the carrier with the live ids, a full table and the slot swap: carrier before, after, last") {
	for (int layout = 0; layout < 3; ++layout) StoredLayout(testCase, layout);
}

KT1_CASE("X1-CAPTURE-BASE", "a captured veteran's successor keeps the old unit's level-0 health, not one with its upgrade health folded in") {
	Fixture f;
	f.Add(1, TANK, 0);                                                           // control: never captured
	f.Add(2, TANK, 0);                                                           // the veteran to capture
	for (const int32_t u : {1, 2}) {
		Credit(f.state, f.cx, u, 200, f.world);                                  // level 1: 110 max
		f.world.units[u].maxHp += 50;                                            // an upgrade's additive health (AbilitiesUpgrades R1)
		f.world.units[u].hp = 80;
	}
	KT1_CHECK_EQ(Level(f, 2), 1);
	const float oldMax = f.world.units[2].maxHp;                                 // 160
	const float base = CapturedBase(f.state, f.cx, 2, oldMax, 1);
	KT1_CHECK(std::fabs(base - 100.0f) < 1e-4f);                                 // the stored base, not 160 / 1.1
	f.Add(3, TANK, 1);                                                           // the successor: new id, new team
	f.world.units[3].maxHp = oldMax;                                             // WalkCapture's CaptureCarry
	f.world.units[3].hp = 80;
	Carry(f.state, 3, true, Xp(f, 2), 1);
	SetBase(f.state, f.cx, 3, base, f.world);
	Credit(f.state, f.cx, 1, 200, f.world);                                      // both reach level 2
	Credit(f.state, f.cx, 3, 200, f.world);
	KT1_CHECK_EQ(Level(f, 3), Level(f, 1));
	KT1_CHECK(std::fabs(f.world.units[3].maxHp - f.world.units[1].maxHp) < 1e-4f);   // same as the unit left uncaptured
	KT1_CHECK(std::fabs(CapturedBase(f.state, f.cx, 99, 165.0f, 1) - 150.0f) < 1e-4f);   // nothing stored: the old derivation
}
