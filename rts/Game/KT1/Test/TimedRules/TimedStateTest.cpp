/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/TimedRules/TimedState.h (step S21), engine-free: cmb_stun.lua, cmb_charge.lua and cmb_crush.lua as the Lua has
// them. Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/TimedRules/TimedState.h"
#include "Game/KT1/Core/UnitScript/Shots.h"

#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace KT1::Core::TimedRules;

namespace {

constexpr int32_t AREA = 1, SINGLE = 2, GATED = 3, CHARGED = 4;     // weapon defs (0: none)
constexpr int32_t TANK = 0, WALL = 1, CRUSHER = 2, PLANE = 3;      // unit defs
constexpr int32_t ANYTHING = 0, GRADE1 = 1, RAMPART = 2;           // class ids

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float vel[3] = {};
	float radius = 10;
	bool dead = false, neutral = false, air = false, order = false, stunParam = false;
};

struct FakeWorld : TimedWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, float> paralyze;
	std::vector<std::pair<int32_t, int32_t>> destroyed;   // (unit, attacker)
	struct Req { int32_t team; float want; int32_t unit, weapon; };
	std::vector<Req> requests;
	std::vector<ChargeProgress> progress;
	std::vector<ChargeFired> fired;
	TimedState* state = nullptr;

	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b || (a <= 1 && b <= 1 && a >= 0 && b >= 0); }   // 0 and 1 allied
	bool Neutral(int32_t u) override { return units.count(u) && units[u].neutral; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; return true; }
	bool MidPosition(int32_t u, float (&p)[3]) override { return Position(u, p); }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float Radius(int32_t u) override { return units.count(u) ? units[u].radius : 0; }
	bool InAirLayer(int32_t u) override { return units.count(u) && units[u].air; }
	bool HasOrder(int32_t u) override { return units.count(u) && units[u].order; }
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		for (auto it = units.rbegin(); it != units.rend(); ++it) {   // descending: the core must sort
			const float dx = it->second.pos[0] - p[0], dy = it->second.pos[1] - p[1], dz = it->second.pos[2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(it->first);
		}
	}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void SetParalyze(int32_t u, float d) override { paralyze[u] = d; }
	void Destroy(int32_t u, int32_t a) override {
		destroyed.push_back({u, a});
		units.erase(u);
		if (state) TimedUnitDestroyed(*state, u);        // the engine calls UnitDestroyed inside DestroyUnit
	}
	struct Dam { int32_t unit; float damage; int32_t attacker; };
	std::vector<Dam> damaged;
	void DamageUnit(int32_t u, float d, int32_t a) override { damaged.push_back({u, d, a}); }
	bool DamageActive() override { return true; }
	float ArmourMult(int32_t, const char*) override { return 1.0f; }
	bool StunParam(int32_t u) override { return units.count(u) && units[u].stunParam; }
	void WriteStunParam(int32_t u, bool on) override { if (units.count(u)) units[u].stunParam = on; }
	void RequestEnergy(int32_t team, float want, int32_t unit, int32_t weapon) override { requests.push_back({team, want, unit, weapon}); }
	float chargeEnergy = 1, chargeSpeed = 1;
	bool carries = true;
	float ChargeEnergy(int32_t) override { return chargeEnergy; }
	float ChargeSpeed(int32_t) override { return chargeSpeed; }
	bool EnergyCarries(int32_t, float, float) override { return carries; }
	void Show(const ChargeProgress& e) override { progress.push_back(e); }
	void Show(const ChargeFired& e) override { fired.push_back(e); }
};

StunEntry Entry(float seconds, float radius, std::vector<int32_t> allow, std::vector<int32_t> deny, int sps) {
	StunEntry e;
	e.seconds = seconds;
	e.steps = static_cast<int32_t>(std::floor(seconds * sps + 0.5f));
	e.radius = radius;
	e.allow = std::move(allow);
	e.deny = std::move(deny);
	return e;
}

TimedDefs Defs(int sps) {
	TimedDefs d;
	d.classNames = {"anything", "grade_1", "rampart"};
	d.stuns.resize(5);
	d.stuns[AREA].entries = {Entry(2.0f, 24.0f, {GRADE1}, {RAMPART}, sps)};
	d.stuns[SINGLE].entries = {Entry(1.0f, 0.0f, {}, {}, sps)};
	d.stuns[GATED].entries = {Entry(2.0f, 24.0f, {ANYTHING}, {}, sps)};
	d.stuns[GATED].needsUpgrade = true;
	d.charges.resize(5);
	d.charges[CHARGED] = {30.0f, 15.0f};            // cost 30, 15 a second: two seconds
	d.units.resize(4);
	d.units[TANK].classes = {GRADE1};
	d.units[TANK].weapons[0] = AREA;
	d.units[TANK].weapons[1] = CHARGED;
	d.units[WALL].classes = {GRADE1, RAMPART};
	d.units[WALL].crushable = true;
	d.units[CRUSHER].crusher = true;
	d.units[PLANE].classes = {GRADE1};
	return d;
}

struct Fixture {
	explicit Fixture(int sps) : defs(Defs(sps)), params(MakeTimedParams(config, sps)), cx{defs, params} {
		state.Init(64, config);
		world.state = &state;
	}
	void Add(int32_t id, FakeUnit u) { world.units[id] = u; TimedUnitCreated(state, cx, id, u.def); }
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

FakeUnit At(float x, int32_t team, int32_t def = TANK) { FakeUnit u; u.pos[0] = x; u.team = team; u.def = def; return u; }

} // namespace

KT1_CASE("TMR-ROWS", "the three rows in the gadgets' file order; the stun row ends with clear_paralyze") {
	Fixture f(30);
	KT1_CHECK_EQ(RuleIndex(f.state, "charge"), 0);
	KT1_CHECK_EQ(RuleIndex(f.state, "crush"), 1);
	KT1_CHECK_EQ(RuleIndex(f.state, "stun"), 2);
	KT1_CHECK_EQ(RuleIndex(f.state, "nothing"), NONE);
	KT1_CHECK_EQ(f.params.chargeLookSteps, 4);                 // cmb_charge SEND_EVERY at 30
	KT1_CHECK_EQ(MakeTimedParams(f.config, 10).chargeLookSteps, 1);
}

KT1_CASE("TMR-CMB-023-R1", "an entry stuns a unit with an allowed class and no excluded one; none allowed: any; 'anything' passes all") {
	Fixture f(30);
	f.Add(1, At(0, 0));                                        // firer
	f.Add(2, At(5, 2));                                        // enemy tank: grade_1
	f.Add(3, At(6, 2, WALL));                                  // enemy wall: grade_1 and rampart (excluded)
	const float at[3] = {5, 0, 0};
	StunExplosion(f.state, f.cx, AREA, at, 1, 10, f.world);
	KT1_CHECK(Stunned(f.state, 2));
	KT1_CHECK(!Stunned(f.state, 3));
	KT1_CHECK(!Stunned(f.state, 1));                           // own unit
	KT1_CHECK_EQ(f.world.paralyze[2], 100.0f * 10.0f);         // paralysis = max health x paralyze_over
}

KT1_CASE("TMR-CMB-023-R2", "area: enemies within the 3-D radius, edge inside, neutral counts, allies not; single: the nearest unit whose radius holds the point") {
	Fixture f(30);
	f.Add(1, At(0, 0));
	f.Add(2, At(24, 2));                                       // on the edge
	f.Add(3, At(25, 2));                                       // outside
	f.Add(4, At(10, 1));                                       // allied team
	FakeUnit n = At(12, 0); n.neutral = true; f.Add(5, n);     // neutral: an enemy
	const float at[3] = {0, 0, 0};
	StunExplosion(f.state, f.cx, AREA, at, 1, 0, f.world);
	KT1_CHECK(Stunned(f.state, 2));
	KT1_CHECK(!Stunned(f.state, 3));
	KT1_CHECK(!Stunned(f.state, 4));
	KT1_CHECK(Stunned(f.state, 5));
	KT1_CHECK_EQ(static_cast<int>(f.state.stunLog.size()), 2);
	KT1_CHECK_EQ(f.state.stunLog[0].unit, 2);                  // id order
	Fixture g(30);
	g.Add(1, At(-100, 0));
	g.Add(7, At(40, 2));
	g.Add(8, At(48, 2));
	const float near8[3] = {47, 0, 0};
	StunExplosion(g.state, g.cx, SINGLE, near8, 1, 0, g.world);
	KT1_CHECK(Stunned(g.state, 8));
	KT1_CHECK(!Stunned(g.state, 7));
	const float ground[3] = {200, 0, 0};
	StunExplosion(g.state, g.cx, SINGLE, ground, 1, 0, g.world);
	KT1_CHECK_EQ(static_cast<int>(g.state.stunLog.size()), 1);
}

KT1_CASE("TMR-CMB-023-R3-R5-R6", "never the Air layer; a gone firer stuns nobody; a gated weapon only while enabled") {
	Fixture f(30);
	f.Add(1, At(0, 0));
	FakeUnit p = At(5, 2, PLANE); p.air = true; f.Add(2, p);
	f.Add(3, At(6, 2));
	const float at[3] = {0, 0, 0};
	StunExplosion(f.state, f.cx, GATED, at, 1, 0, f.world);
	KT1_CHECK(!Stunned(f.state, 3));                           // R6: not enabled
	SetStunEnabled(f.state, 1, true, f.world);
	KT1_CHECK(f.world.units[1].stunParam);
	StunExplosion(f.state, f.cx, GATED, at, 1, 0, f.world);
	KT1_CHECK(Stunned(f.state, 3));
	KT1_CHECK(!Stunned(f.state, 2));                           // R3
	f.world.units[1].dead = true;
	f.world.units[4] = At(4, 2); TimedUnitCreated(f.state, f.cx, 4, TANK);
	StunExplosion(f.state, f.cx, AREA, at, 1, 0, f.world);
	KT1_CHECK(!Stunned(f.state, 4));                           // R5
	StunExplosion(f.state, f.cx, AREA, at, NONE, 0, f.world);
	KT1_CHECK(!Stunned(f.state, 4));
}

KT1_RATE_CASE("TMR-CMB-023-R4-R8", "a stun lasts its time from the hit; a later hit keeps the later end, never adds; the end clears paralysis") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, At(0, 0));
	f.Add(2, At(5, 2));
	const float at[3] = {5, 0, 0};
	const int32_t row = RuleIndex(f.state, "stun");
	StunExplosion(f.state, f.cx, AREA, at, 1, 0, f.world);
	KT1_CHECK_EQ(DueStep(f.state, row, 2), 2 * sps);
	StunExplosion(f.state, f.cx, SINGLE, at, 1, sps / 2, f.world);   // 1 s at 0.5 s ends earlier: refused
	KT1_CHECK_EQ(DueStep(f.state, row, 2), 2 * sps);
	StunExplosion(f.state, f.cx, AREA, at, 1, sps, f.world);         // 2 s at 1 s: the later end
	KT1_CHECK_EQ(DueStep(f.state, row, 2), 3 * sps);
	KT1_CHECK_EQ(static_cast<int>(f.state.stunLog.size()), 2);
	RunDue(f.state, f.cx, 2 * sps, f.world);                          // the old end comes out and is skipped
	KT1_CHECK(Stunned(f.state, 2));
	KT1_CHECK_EQ(f.world.paralyze[2], 1000.0f);
	RunDue(f.state, f.cx, 3 * sps - 1, f.world);
	KT1_CHECK(Stunned(f.state, 2));
	RunDue(f.state, f.cx, 3 * sps, f.world);
	KT1_CHECK(!Stunned(f.state, 2));
	KT1_CHECK_EQ(f.world.paralyze[2], 0.0f);
	StunExplosion(f.state, f.cx, AREA, at, 1, 3 * sps + 1, f.world);
	f.world.units.erase(2);
	TimedUnitDestroyed(f.state, 2);
	f.world.paralyze.clear();
	RunDue(f.state, f.cx, 6 * sps, f.world);
	KT1_CHECK(f.world.paralyze.empty());                              // a destroyed unit is not touched
}

KT1_CASE("TMR-STUN-EXPIRY", "timer expiry releases a unit immediately unless transport independently holds it") {
	KT1_CHECK(StunState(101, 100, false, false, false));
	KT1_CHECK(!StunState(0, 100, false, false, false));
	KT1_CHECK(StunState(0, 100, true, false, false));
	KT1_CHECK(!StunState(0, 100, true, true, false));
	KT1_CHECK(!StunState(0, 100, true, false, true));
	KT1_CHECK(StunState(101, 100, true, false, true));
}

KT1_CASE("TMR-STUN-LOG", "the stun log keeps the newest stun_log_cap entries") {
	Fixture f(30);
	f.params.stunLogCap = 3;
	f.Add(1, At(0, 0));
	f.Add(2, At(5, 2));
	const float at[3] = {5, 0, 0};
	for (int i = 0; i < 5; ++i) StunExplosion(f.state, f.cx, AREA, at, 1, i * 100, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.state.stunLog.size()), 3);
	KT1_CHECK_EQ(f.state.stunLog[0].step, 200);
}

KT1_RATE_CASE("TMR-ECO-018-R2-R5", "a charged weapon fires only when full; it starts at its first target, draws drain per second, and a tick counts once paid in full") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, At(0, 3));
	f.state.keepShots = true;
	RunCharges(f.state, f.cx, 0, f.world);
	KT1_CHECK(f.world.requests.empty());                          // no slot yet
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 1, 0, f.world));       // weapon 1 is not charged: fires
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, 0, f.world));      // R5: starts charging, not full
	RunCharges(f.state, f.cx, 1, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 1);
	KT1_CHECK_EQ(f.world.requests[0].team, 3);
	KT1_CHECK(std::fabs(f.world.requests[0].want - 15.0f / sps) < 1e-6f);
	ChargeGrant(f.state, f.cx, 1, 2, f.world.requests[0].want, 0.0f);   // R4: zero supply keeps the progress
	RunCharges(f.state, f.cx, 2, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 2);
	ChargeGrant(f.state, f.cx, 1, 2, f.world.requests[1].want, 0.5f);
	const auto slot = f.state.units.index.SlotOf(1);
	// PARITY:faf-re CEconomyEvent.cpp:714: a tick of 1.5 energy paid in part does not count; CEconomy.cpp:236-242: its rest is asked
	KT1_CHECK_EQ(f.state.charge[slot][1].drawn, 0.0f);
	KT1_CHECK(std::fabs(f.state.charge[slot][1].rest - (1.5f - 7.5f / sps)) < 1e-5f);
	KT1_CHECK(std::fabs(f.state.charge[slot][1].pending) < 1e-6f);
	ChargeSet(f.state, f.cx, 1, 2, 29.0f, f.world);
	f.world.requests.clear();
	RunCharges(f.state, f.cx, 3, f.world);
	const float want = 10.0f / sps;                                // the last tick, 1.0, over its tenth of a second
	KT1_CHECK(std::fabs(f.world.requests[0].want - want) < 1e-5f);   // never more than the cost leaves
	ChargeGrant(f.state, f.cx, 1, 2, f.world.requests[0].want, 1.0f);
	if (want >= 1.0f) {
		KT1_CHECK(!f.state.charge[slot][1].charging);
		KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, 4, f.world));
		KT1_CHECK_EQ(f.state.charge[slot][1].drawn, 0.0f);            // R2: the next charge starts
		KT1_CHECK(f.state.charge[slot][1].charging);
		KT1_CHECK_EQ(static_cast<int>(f.state.shotLog.size()), 1);
		KT1_CHECK_EQ(static_cast<int>(f.world.fired.size()), 1);
	} else {
		KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, 4, f.world));
	}
}

KT1_RATE_CASE("TMR-ECO-018-R5-ARM", "a finished unit's charged weapon charges while idle, before any target; a first-shot-free weapon starts full and fires at once") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.defs.charges.resize(6);
	f.defs.charges[5] = {30.0f, 15.0f, true};      // first shot free
	f.defs.units[PLANE].weapons[0] = 5;
	f.Add(1, At(0, 3));
	ChargeArm(f.state, f.cx, 1, f.world);
	RunCharges(f.state, f.cx, 1, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 1);   // idle: drawing with no target
	KT1_CHECK(std::fabs(f.world.requests[0].want - 15.0f / sps) < 1e-6f);
	ChargeSet(f.state, f.cx, 1, 2, 30.0f, f.world);
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, 2, f.world));       // full at the first target: fires at once
	FakeUnit p = At(0, 3); p.def = PLANE;
	f.Add(2, p);
	ChargeArm(f.state, f.cx, 2, f.world);
	KT1_CHECK(ChargeFire(f.state, f.cx, 2, 1, 3, f.world));       // free first shot
	KT1_CHECK(!ChargeFire(f.state, f.cx, 2, 1, 3, f.world));      // then a full charge each shot
	FakeUnit q = At(0, 3); q.def = PLANE;
	f.Add(3, q);                                                  // no finish seen: the first target starts it, still free
	KT1_CHECK(ChargeFire(f.state, f.cx, 3, 1, 4, f.world));
}

KT1_CASE("TMR-ECO-018-GIVEN", "a gifted or captured unit's weapon charge starts again") {
	Fixture f(10);
	f.Add(1, At(0, 3));
	ChargeArm(f.state, f.cx, 1, f.world);
	ChargeSet(f.state, f.cx, 1, 2, 30.0f, f.world);
	TimedUnitGiven(f.state, f.cx, 1, true, f.world);
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, 1, f.world));   // the full charge did not come along
	f.world.requests.clear();
	RunCharges(f.state, f.cx, 2, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 1);   // and the new one draws
	const auto asked = f.world.requests[0];
	TimedUnitGiven(f.state, f.cx, 1, true, f.world);
	ChargeGrant(f.state, f.cx, asked.unit, asked.weapon, asked.want, 1.0f);   // the old army's ask, answered late
	KT1_CHECK_EQ(f.state.charge[f.state.units.index.SlotOf(1)][1].drawn, 0.0f);
}

KT1_RATE_CASE("TMR-ECO-018-ADJACENCY", "a bonus on weapon energy and rate of fire scales what a charge pays and how fast it fills, as the unit had them when it began") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, At(0, 3));
	f.world.chargeEnergy = 0.5f;
	f.world.chargeSpeed = 2.0f;
	ChargeArm(f.state, f.cx, 1, f.world);
	float paid = 0;
	int steps = 0;
	for (; steps < 3 * sps && !ChargeFire(f.state, f.cx, 1, 2, steps, f.world); ++steps) {
		f.world.requests.clear();
		RunCharges(f.state, f.cx, steps, f.world);
		if (steps == 0) f.world.chargeEnergy = f.world.chargeSpeed = 1.0f;       // the generator is gone: this charge keeps its terms
		for (const auto& q : f.world.requests) { paid += q.want; ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, 1.0f); }
	}
	KT1_CHECK(steps == sps || steps == sps + 1);                  // cost 30 at 15 a second, twice as fast: one second (and a rounding step)
	KT1_CHECK(std::fabs(paid - 15.0f) < 0.01f);                   // and half the energy
	f.world.requests.clear();
	RunCharges(f.state, f.cx, steps, f.world);
	KT1_CHECK(std::fabs(f.world.requests[0].want - 15.0f / sps) < 1e-6f);   // the next charge: without the bonus
}

KT1_RATE_CASE("TMR-ECO-018-SAME-STEP", "a charge completed in a step is too late for that step's shot and in time for the next") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, At(0, 3));
	ChargeArm(f.state, f.cx, 1, f.world);
	const auto slot = f.state.units.index.SlotOf(1);
	int step = 0;
	while (f.state.charge[slot][1].charging && step < 5 * sps) {
		++step;
		f.world.requests.clear();
		RunCharges(f.state, f.cx, step, f.world);
		const auto asked = f.world.requests;
		for (const auto& q : asked) ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, 1.0f, step);
	}
	KT1_CHECK(!f.state.charge[slot][1].charging && step >= 2 * sps);          // cost 30 at 15 a second
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, step, f.world));
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, step + 1, f.world));
}

KT1_CASE("TMR-ECO-018-READY", "asking whether the charge is complete takes nothing; the shot does") {
	Fixture f(30);
	f.Add(1, At(0, 3));
	KT1_CHECK(!ChargeReady(f.state, f.cx, 1, 2, 0, f.world));                  // not armed: the first call starts the charge
	KT1_CHECK(f.state.charge[f.state.units.index.SlotOf(1)][1].charging);
	ChargeSet(f.state, f.cx, 1, 2, 30.0f, f.world);
	KT1_CHECK(ChargeReady(f.state, f.cx, 1, 2, 1, f.world) && ChargeReady(f.state, f.cx, 1, 2, 2, f.world));
	KT1_CHECK(f.world.fired.empty());
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, 3, f.world) && !ChargeReady(f.state, f.cx, 1, 2, 4, f.world));
}

KT1_RATE_CASE("TMR-ECO-018-CROWD", "beside others a charge of two seconds takes 13 times as long at 75 % supply and 25 times at 50 %") {
	// PARITY:faf-re CEconomyEvent.cpp:708-744, CEconomy.cpp:236-242, 458-459: each settle pays its share of the tick's rest
	const int sps = testCase.StepsPerSecond();
	for (const auto& [share, seconds] : {std::pair{1.0f, 2.0f}, std::pair{0.75f, 26.0f}, std::pair{0.5f, 50.0f}}) {
		Fixture f(sps);
		f.Add(1, At(0, 3));
		ChargeArm(f.state, f.cx, 1, f.world);
		const auto slot = f.state.units.index.SlotOf(1);
		float paid = 0;
		int step = 0;
		while (f.state.charge[slot][1].charging && step < 60 * sps) {
			RunCharges(f.state, f.cx, step, f.world);
			if (++step % (sps / 10) != 0) continue;               // the settle, ten a second
			for (const auto& q : f.world.requests) { paid += q.want * share; ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, share); }
			f.world.requests.clear();
		}
		KT1_CHECK(std::fabs(static_cast<float>(step) / sps - seconds) < 0.05f * seconds);
		KT1_CHECK(std::fabs(paid - 30.0f) < 0.01f);               // slower, not dearer
	}
}

KT1_RATE_CASE("TMR-ECO-018-WHOLE-TICKS", "a charge of 0.87 s is paid in 8 ticks, 13 settles each at 75 % supply, and a late answer after a reset counts nothing") {
	// PARITY:faf-re CEconomyEvent.cpp:635, 648-653
	const int sps = testCase.StepsPerSecond();
	for (const auto& [share, settles] : {std::pair{1.0f, 8}, std::pair{0.75f, 104}}) {
		Fixture f(sps);
		f.defs.charges[CHARGED].drain = f.defs.charges[CHARGED].cost / 0.87f;
		f.Add(1, At(0, 3));
		ChargeArm(f.state, f.cx, 1, f.world);
		const auto slot = f.state.units.index.SlotOf(1);
		float paid = 0;
		int step = 0, n = 0;
		while (f.state.charge[slot][1].charging && n < 1000) {
			RunCharges(f.state, f.cx, step, f.world);
			if (++step % (sps / 10) != 0) continue;
			++n;
			for (const auto& q : f.world.requests) { paid += q.want * share; ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, share); }
			f.world.requests.clear();
		}
		KT1_CHECK_EQ(n, settles);
		KT1_CHECK(std::fabs(paid - f.defs.charges[CHARGED].cost) < 0.01f);
		ChargeSet(f.state, f.cx, 1, 2, 0, f.world);
		ChargeGrant(f.state, f.cx, 1, 2, 1.0f, 1.0f);
		KT1_CHECK_EQ(f.state.charge[slot][1].drawn, 0.0f);
	}
}

KT1_CASE("TMR-ECO-018-BEAM", "a beam's charge waits until the store or the income carries it, and runs on once begun") {
	Fixture f(30);
	f.defs.charges[CHARGED].beam = true;
	f.Add(1, At(0, 3));
	f.world.carries = false;
	ChargeArm(f.state, f.cx, 1, f.world);
	RunCharges(f.state, f.cx, 0, f.world);
	KT1_CHECK(f.world.requests.empty());
	f.world.carries = true;
	RunCharges(f.state, f.cx, 1, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 1);
	f.world.carries = false;
	RunCharges(f.state, f.cx, 2, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.requests.size()), 2);
}

// PARITY: lua/sim/weapons/DefaultBeamWeapon.lua:278-292, DefaultProjectileWeapon.lua:130, 405, 417, 1151. It said the charge was asked about again
// at the shot and lost: a misreading, the question comes before the wait for the charge
KT1_CASE("TMR-ECO-018-BEAM-SHOT", "a free first beam the economy cannot carry does not fire and stays free; a charge that has begun ends in a shot") {
	Fixture f(30);
	f.defs.charges[CHARGED].beam = true;
	f.Add(1, At(0, 3));
	ChargeSet(f.state, f.cx, 1, 2, 30.0f, f.world);
	f.world.carries = false;
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, 0, f.world));
	KT1_CHECK(f.world.fired.empty());
	f.world.carries = true;
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, 1, f.world));       // carried now: the same shot
	KT1_CHECK_EQ(static_cast<int>(f.world.fired.size()), 1);
	RunCharges(f.state, f.cx, 2, f.world);                        // the next charge begins while the economy carries it
	f.world.carries = false;                                      // and empties the store
	int step = 3;
	while (f.state.charge[f.state.units.index.SlotOf(1)][1].charging && step < 9000) {
		for (const auto& q : f.world.requests) ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, 1.0f);
		f.world.requests.clear();
		RunCharges(f.state, f.cx, step++, f.world);
	}
	KT1_CHECK(step < 9000);
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 2, step, f.world));
	RunCharges(f.state, f.cx, step + 1, f.world);
	KT1_CHECK(f.world.requests.empty());                          // no store: the next charge does not begin
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, 2, step + 1, f.world));
}

KT1_CASE("TMR-ECO-018-CARRIES", "the store or the income carries a beam, each at its exact value; the income is asked only when the store is short") {
	int asked = 0;
	const auto income = [&](float e) { return [&asked, e] { ++asked; return e; }; };
	KT1_CHECK(EconomyCarries(72000, 72000, 5000, income(0)) && asked == 0);
	KT1_CHECK(EconomyCarries(100, 72000, 5000, income(5000)) && asked == 1);
	KT1_CHECK(!EconomyCarries(71999, 72000, 5000, income(4999)));
}

KT1_RATE_CASE("TMR-ECO-018-LOOK", "progress is told every look period while it changes, at most charge_look_cap events a step (a dropped one counts as told); wind-up at 1 tells the shot") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.params.chargeLookCap = 2;
	for (int32_t u = 1; u <= 4; ++u) { f.Add(u * 4, At(0, 3)); ChargeFire(f.state, f.cx, u * 4, 2, 0, f.world); }
	const int L = f.params.chargeLookSteps;
	RunCharges(f.state, f.cx, L, f.world);                          // (step + unit) % L == 0 for every unit (ids are multiples of 4)
	KT1_CHECK_EQ(static_cast<int>(f.world.progress.size()), 2);    // capped
	f.world.progress.clear();
	RunCharges(f.state, f.cx, 2 * L, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.progress.size()), 0);    // unchanged; the two the cap dropped count as told (cmb_charge sets sent first)
	f.world.fired.clear();
	ChargeWind(f.state, f.cx, 4, 1, 1.0f, 2 * L + 1, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.fired.size()), 1);
}

KT1_CASE("TMR-CMB-017", "a moving crusher (or one with an order) destroys enemy crushables in contact; not allied, not other units, not when idle") {
	Fixture f(30);
	FakeUnit c = At(0, 0, CRUSHER); c.vel[0] = 1; f.Add(1, c);
	f.Add(2, At(30, 2, WALL));                                      // 10 + 24 + 10 = 44: in contact
	f.Add(3, At(30, 1, WALL));                                      // allied wall
	f.Add(4, At(20, 2, TANK));                                      // not crushable
	f.Add(5, At(50, 2, WALL));                                      // too far
	RunCrush(f.state, f.cx, 0, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.destroyed.size()), 1);
	KT1_CHECK_EQ(f.world.destroyed[0].first, 2);
	KT1_CHECK_EQ(f.world.destroyed[0].second, 1);
	f.Add(6, At(-30, 2, WALL));
	f.world.units[1].vel[0] = 0;
	RunCrush(f.state, f.cx, 1, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.destroyed.size()), 1);    // idle, no order
	f.world.units[1].order = true;
	RunCrush(f.state, f.cx, 2, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.destroyed.size()), 2);    // blocked in front of it with an order
	f.world.units.erase(1);
	TimedUnitDestroyed(f.state, 1);
	KT1_CHECK(f.state.crushers.Empty());
}

KT1_RATE_CASE("TMR-WHEEL", "Arm keeps the later end; ends come out row by row in unit order; a registered end effect runs") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	for (int32_t u = 1; u <= 3; ++u) f.Add(u, At(0, 0));
	struct Seen { std::vector<std::pair<int32_t, int32_t>> ends; } seen;
	SetEffect(f.state, "", [](void* c, int32_t unit, int32_t rule, bool start) {
		if (!start) static_cast<Seen*>(c)->ends.push_back({rule, unit});
	}, &seen);
	KT1_CHECK(Arm(f.state, 1, 3, sps));
	KT1_CHECK(Arm(f.state, 0, 2, sps));
	KT1_CHECK(Arm(f.state, 0, 1, sps));
	KT1_CHECK(!Arm(f.state, 0, 1, sps - 1));
	KT1_CHECK(!Arm(f.state, 5, 1, sps));                            // no such row
	RunDue(f.state, f.cx, sps, f.world);
	KT1_CHECK_EQ(static_cast<int>(seen.ends.size()), 3);
	KT1_CHECK((seen.ends[0] == std::pair<int32_t, int32_t>{0, 1}));
	KT1_CHECK((seen.ends[1] == std::pair<int32_t, int32_t>{0, 2}));
	KT1_CHECK((seen.ends[2] == std::pair<int32_t, int32_t>{1, 3}));
	KT1_CHECK(Arm(f.state, 0, 1, sps + 600 * sps));                 // beyond the ring
	RunDue(f.state, f.cx, sps + 600 * sps, f.world);
	KT1_CHECK_EQ(static_cast<int>(seen.ends.size()), 4);
	Disarm(f.state, 0, 2);
	KT1_CHECK_EQ(DueStep(f.state, 0, 2), NONE);
}

KT1_CASE("TMR-LIMITS", "weapon numbers 1 to MAX_UNIT_WEAPONS have a charge slot, others none; rows past MAX_RULES are not read") {
	Fixture f(30);
	f.defs.units[TANK].weapons[MAX_UNIT_WEAPONS - 1] = CHARGED;
	f.Add(1, At(0, 3));
	KT1_CHECK(!ChargeFire(f.state, f.cx, 1, MAX_UNIT_WEAPONS, 0, f.world));   // the last number: a charged weapon, not full
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, MAX_UNIT_WEAPONS + 1, 0, f.world)); // past the last: no slot, it fires
	KT1_CHECK(ChargeFire(f.state, f.cx, 1, 0, 0, f.world));                    // weapon numbers start at 1
	TimedRulesConfig many;
	for (int i = 0; i < MAX_RULES + 2; ++i) many.rows.push_back({"extra" + std::to_string(i), "Armed", 0, "", ""});
	TimedState s;
	s.Init(8, many);
	KT1_CHECK_EQ(static_cast<int>(s.rowIds.size()), MAX_RULES);
	KT1_CHECK_EQ(RuleIndex(s, "extra" + std::to_string(MAX_RULES)), NONE);
}

KT1_CASE("TMR-EMP-CHARGE", "the deputy's EMP charge: the stun lasts by tier, spares the excluded, and stops when the upgrade goes") {
	Fixture f(30);
	f.defs.stuns[GATED].entries = {Entry(4.0f, 24.0f, {GRADE1}, {RAMPART}, 30), Entry(3.0f, 24.0f, {ANYTHING}, {GRADE1}, 30)};
	f.Add(1, At(0, 0));
	f.Add(2, At(5, 2));
	f.Add(3, At(6, 2, WALL));
	const float at[3] = {5, 0, 0};
	SetStunEnabled(f.state, 1, true, f.world);
	StunExplosion(f.state, f.cx, GATED, at, 1, 0, f.world);
	KT1_CHECK(Stunned(f.state, 2));
	KT1_CHECK(!Stunned(f.state, 3));
	SetStunEnabled(f.state, 1, false, f.world);
	f.Add(4, At(4, 2));
	StunExplosion(f.state, f.cx, GATED, at, 1, 1, f.world);
	KT1_CHECK(!Stunned(f.state, 4));
	KT1_CHECK(!f.world.units[1].stunParam);
}

namespace {
// a unit script's gun: the shot rules ask the charge rule, as UnitScriptShots.cpp's World does
struct ChargedGun final : KT1::Core::UnitScript::ShotWorld {
	ChargedGun(Fixture& fixture, int32_t u, int32_t w) : f(fixture), unit(u), weapon(w) {}
	bool HasCharge() override { return true; }
	void Wind(float) override {}
	bool Ready() override { return ChargeReady(f.state, f.cx, unit, weapon, step, f.world); }
	bool Fire() override { return ChargeFire(f.state, f.cx, unit, weapon, step, f.world); }
	bool Pay(float) override { return false; }
	Fixture& f;
	int32_t unit, weapon, step = 0;
};
} // namespace

KT1_RATE_CASE("CMB-003-G2-G3", "with a full store the charge sets the pace, in whole turns of the fire clock; an empty store allows the free first shot and no other") {
	const int sps = testCase.StepsPerSecond();
	for (const bool full : {true, false}) {
		Fixture f(sps);
		f.defs.charges[CHARGED].firstFree = !full;     // G2: cost 30 at 15 a second, two seconds; G3: the same, first shot free
		f.Add(1, At(0, 3));
		ChargeArm(f.state, f.cx, 1, f.world);
		KT1::Core::UnitScript::ShotDef gun;
		gun.cost = 30;
		gun.clock = 1;                                 // the fire period: one second
		KT1::Core::UnitScript::ShotState shot;
		ChargedGun world(f, 1, 2);
		std::vector<int> shots;
		int ready = 0;                                 // CWeapon's reload
		for (int step = 1; step <= 15 * sps; ++step) {
			// a frame of the game: the charge asks, the economy settles ten times a second, and then the gun is asked
			RunCharges(f.state, f.cx, step, f.world);
			if (step % (sps / 10) == 0) {
				const auto asked = std::move(f.world.requests);
				f.world.requests.clear();
				for (const auto& q : asked) ChargeGrant(f.state, f.cx, q.unit, q.weapon, q.want, full ? 1.0f : 0.0f, step);
			}
			world.step = step;
			if (step < 5 * sps || step < ready) continue;                        // five idle seconds, then ten with an enemy
			if (KT1::Core::UnitScript::Block(gun, shot, 7, step, sps, world)) continue;
			shots.push_back(step);
			ready = step + sps;
		}
		KT1_CHECK(!shots.empty() && shots[0] == 5 * sps);
		if (!full) {
			KT1_CHECK_EQ(static_cast<int>(shots.size()), 1);
			continue;
		}
		// the charge takes two seconds from the shot on; the call at two seconds comes before the last of it is paid, so the third one fires
		KT1_CHECK_EQ(static_cast<int>(shots.size()), 4);
		for (size_t i = 1; i < shots.size(); ++i) KT1_CHECK_EQ(shots[i] - shots[i - 1], 3 * sps);
	}
}
