/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core cases, port 13-094: the stun pulse that grows in slices. Fixture positions are invented (DESIGN);
// the slice values are the original's (PARITY:G0-CMD), at 10 steps a second where a step is one of its ticks.

#include "../KT1Test.h"

#include "Game/KT1/Core/TimedRules/StunPulse.h"
#include "Game/KT1/Core/TimedRules/TimedSave.h"
#include "Game/KT1/Core/TimedRules/TimedState.h"

#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace KT1::Core::TimedRules;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t PLAIN = 0, TREAD = 1, EXPERIMENTAL = 2;     // unit defs

struct FakeUnit {
	int32_t def = PLAIN, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float midDy = 0;                          // MidPosition above Position (a tall unit's centre sits its radius up)
	float vel[3] = {};
	float radius = 10;
	bool dead = false, neutral = false, air = false, order = false, stunParam = false;
};

struct FakeWorld : TimedWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, float> paralyze;
	struct Dam { int32_t unit; float damage; int32_t attacker; };
	std::vector<Dam> damaged;
	std::map<int32_t, float> armour;          // by unit def; unlisted counts 1
	std::vector<std::string> armourTypes;     // every damage type asked about
	bool damageLive = true;                   // the Damage rule is live (DamageActive)
	TimedState* state = nullptr;

	float reach = 280;                        // elmos: the gun's range
	float PulseReach(int32_t) override { return reach; }
	bool ready = true;
	bool CanStartPulse(int32_t) override { return ready; }
	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b || (a <= 1 && b <= 1 && a >= 0 && b >= 0); }   // 0 and 1 allied
	bool Neutral(int32_t u) override { return units.count(u) && units[u].neutral; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; return true; }
	bool MidPosition(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; p[1] += units[u].midDy; return true; }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float Radius(int32_t u) override { return units.count(u) ? units[u].radius : 0; }
	bool InAirLayer(int32_t u) override { return units.count(u) && units[u].air; }
	bool HasOrder(int32_t u) override { return units.count(u) && units[u].order; }
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {   // as the engine's: by MidPosition, height included
		for (auto it = units.rbegin(); it != units.rend(); ++it) {   // descending: the core must sort
			const float dx = it->second.pos[0] - p[0], dy = it->second.pos[1] + it->second.midDy - p[1], dz = it->second.pos[2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(it->first);
		}
	}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {   // as the engine's after the fix: base XZ, height not pre-filtered
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void SetParalyze(int32_t u, float d) override { paralyze[u] = d; }
	void Destroy(int32_t u, int32_t a) override {
		units.erase(u);
		if (state) TimedUnitDestroyed(*state, u);
		(void)a;
	}
	void DamageUnit(int32_t u, float d, int32_t a) override { damaged.push_back({u, d, a}); }
	bool DamageActive() override { return damageLive; }
	float ArmourMult(int32_t def, const char* type) override {
		armourTypes.push_back(type != nullptr ? type : "");
		const auto it = armour.find(def);
		return it == armour.end() ? 1.0f : it->second;
	}
	bool StunParam(int32_t u) override { return units.count(u) && units[u].stunParam; }
	void WriteStunParam(int32_t u, bool on) override { if (units.count(u)) units[u].stunParam = on; }
	struct Asked { int32_t team; float want; int32_t unit, weapon; };
	std::vector<Asked> asked;                 // not yet answered
	void RequestEnergy(int32_t team, float want, int32_t unit, int32_t weapon) override { asked.push_back({team, want, unit, weapon}); }
	void Show(const ChargeProgress&) override {}
	void Show(const ChargeFired&) override {}
};

struct Fixture {
	explicit Fixture(int32_t rate = 10) : defs(Defs()), params(MakeTimedParams(config, rate)), cx{defs, params} {
		state.Init(64, config);
		world.state = &state;
	}
	static TimedDefs Defs() { TimedDefs d; d.units.resize(3); return d; }
	void Add(int32_t id, FakeUnit u) { world.units[id] = u; TimedUnitCreated(state, cx, id, u.def); }
	void Run(int32_t step) {                  // the two passes in their order, and the economy's answer
		RunPulses(state, cx, step, world);
		RunCharges(state, cx, step, world);
		for (const FakeWorld::Asked& a : std::exchange(world.asked, {})) {
			paid += a.want * share;
			ChargeGrant(state, cx, a.unit, a.weapon, a.want, share);
		}
	}
	float share = 1, paid = 0;                // the army's share of what it asks; energy taken
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

FakeUnit At(float x, int32_t team) { FakeUnit u; u.pos[0] = x; u.team = team; return u; }

} // namespace

KT1_CASE("TMR-PULSE-1", "ten slices grow to the gun's range (here 280 elmos, 28 a slice); nearer slices stun longer (3.6 s first, 0.45 s last)") {
	const StunPulseConfig c = MakeStunPulse(10);
	KT1_CHECK(std::fabs(SliceRadius(c, 280, 1) - 28.0f) < 1e-4f);
	KT1_CHECK(std::fabs(SliceRadius(c, 280, 10) - 280.0f) < 1e-3f);
	KT1_CHECK(std::fabs(SliceSeconds(c, 1) - 3.6f) < 1e-5f);
	KT1_CHECK(std::fabs(SliceSeconds(c, 10) - 0.45f) < 1e-5f);
	KT1_CHECK_EQ(SliceFrame(c, 100, 1), 100);
	KT1_CHECK_EQ(SliceFrame(c, 100, 3), 106);
}

KT1_CASE("TMR-PULSE-2", "a slice hits inside its radius only, and not a protected unit") {
	const StunPulseConfig c = MakeStunPulse(10);
	KT1_CHECK(SliceHits(c, 280, 2, 56.0f * 56.0f, 0, 0));
	KT1_CHECK(!SliceHits(c, 280, 1, 56.0f * 56.0f, 0, 0));
	KT1_CHECK(!SliceHits(c, 280, 2, 1.0f, 10, 11));
	KT1_CHECK(SliceHits(c, 280, 2, 1.0f, 11, 11));
	KT1_CHECK(!SliceHits(c, 280, 11, 1.0f, 0, 0));
}

KT1_CASE("TMR-PULSE-3", "a pulser fires only with an enemy in reach; each enemy is stunned once per pulse; allies and air are spared; it reloads in 50 steps") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(40, 2));     // enemy, slice 2
	f.Add(3, At(240, 2));    // enemy, slice 9
	f.Add(4, At(24, 1));     // ally
	FakeUnit air = At(16, 2); air.air = true; f.Add(5, air);
	SetPulse(f.state, 1, true);
	for (int32_t s = 0; s < 50; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
	KT1_CHECK(f.world.paralyze.count(3) == 1);
	KT1_CHECK(f.world.paralyze.count(4) == 0);
	KT1_CHECK(f.world.paralyze.count(5) == 0);
	f.world.paralyze.clear();
	f.world.units[2].pos[0] = 800; f.world.units[3].pos[0] = 800;
	for (int32_t s = 50; s < 120; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.empty());       // nobody in reach: no pulse
	f.world.units[2].pos[0] = 40;
	f.Run(120);
	KT1_CHECK(f.world.paralyze.count(2) == 0);  // slice 1 covers 28 only
	f.Run(123);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
}

KT1_CASE("TMR-PULSE-REACH", "UAL0001_script.lua:51-54, 270-320: the pulse reaches as far as the main gun at that moment, 22 map units bare and 35 with the last range upgrade") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(18 * 8, 2));
	f.Add(3, At(28 * 8, 2));
	SetPulse(f.state, 1, true);
	f.world.reach = 22 * 8;
	for (int32_t s = 0; s < 50; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.count(2) == 1 && f.world.paralyze.count(3) == 0);
	f.world.reach = 35 * 8;
	for (int32_t s = 50; s < 100; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.count(3) == 1);
}

KT1_CASE("TMR-PULSE-IMMUNE", "UAL0001_unit.bp:955-956: a commander and an aircraft on the ground are spared, a support commander is not") {
	Fixture f;
	f.defs.units[TREAD].pulseImmune = true;
	f.Add(1, At(0, 0));
	FakeUnit spared = At(16, 2); spared.def = TREAD; f.Add(2, spared);
	SetPulse(f.state, 1, true);
	for (int32_t s = 0; s < 50; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.empty() && f.state.pulseReady[f.state.units.index.SlotOf(1)] == 0);   // alone in reach it starts no pulse
	f.Add(3, At(16, 2));
	for (int32_t s = 50; s < 100; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.count(2) == 0 && f.world.paralyze.count(3) == 1);
}

KT1_CASE("TMR-PULSE-DISABLED", "13-056, 13-094: a disabled unit starts no pulse and spends no cooldown") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(2, 2));
	SetPulse(f.state, 1, true);
	f.world.ready = false;
	f.Run(0);
	KT1_CHECK(f.state.pulses.empty() && f.world.paralyze.empty());
	f.world.ready = true;
	f.Run(1);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
}

KT1_CASE("TMR-PULSE-4", "a pulse in flight survives a save round trip; switching it off stops firing") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(3, At(240, 2));
	SetPulse(f.state, 1, true);
	f.Run(0);
	Writer w;
	Save(f.state, w);
	Fixture g;
	g.Add(1, At(0, 0));
	g.Add(3, At(240, 2));
	const std::string bytes = w.Bytes();
	Reader r(bytes);
	KT1_CHECK(Load(g.state, g.cx, r));
	for (int32_t s = 1; s < 50; ++s) g.Run(s);
	KT1_CHECK(g.world.paralyze.count(3) == 1);
	SetPulse(g.state, 1, false);
	g.world.paralyze.clear();
	for (int32_t s = 50; s < 150; ++s) g.Run(s);
	KT1_CHECK(g.world.paralyze.empty());
}

KT1_CASE("TMR-PULSE-RATE", "DS-000191: at 30 steps a second the pulse keeps its seconds: slices 9 steps apart, reload and protection 150 steps") {
	Fixture f(30);
	KT1_CHECK_EQ(f.params.pulse.sliceSteps, 9);
	KT1_CHECK_EQ(f.params.pulse.reloadSteps, 150);
	f.Add(1, At(0, 0));
	f.Add(2, At(270, 2));    // enemy, slice 10: 81 steps after the firing
	SetPulse(f.state, 1, true);
	std::vector<int32_t> stunnedAt;
	for (int32_t s = 0; s < 300; ++s) {
		f.world.paralyze.clear();
		f.Run(s);
		if (f.world.paralyze.count(2) != 0) stunnedAt.push_back(s);
	}
	KT1_CHECK_EQ(static_cast<int>(stunnedAt.size()), 2);
	KT1_CHECK(stunnedAt.size() == 2 && stunnedAt[0] == 81 && stunnedAt[1] == 231);
}

KT1_CASE("TMR-PULSE-PROTECT", "DS-000191: protection counts from the firing, and holds against a second pulser") {
	Fixture f(30);
	f.Add(1, At(0, 0));
	f.Add(2, At(40, 2));     // enemy, slice 2 of either pulser: 9 steps after the firing
	f.Add(6, At(80, 0));
	SetPulse(f.state, 1, true);
	f.Run(0);
	f.Run(9);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
	f.world.paralyze.clear();
	SetPulse(f.state, 1, false);
	SetPulse(f.state, 6, true);
	for (int32_t s = 60; s < 150; ++s) f.Run(s);   // every slice of the second pulse: fired at 60, the last at 141
	KT1_CHECK(f.world.paralyze.empty());
	SetPulse(f.state, 6, false);
	f.state.pulses.push_back({6, 0, 141, 1});       // slice 2 of this one falls on step 150
	f.Run(149);
	KT1_CHECK(f.world.paralyze.empty());
	f.Run(150);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
}

KT1_RATE_CASE("TMR-PULSE-ENERGY", "UAL0001 Chrono Dampener: the first pulse is free, each firing then draws 200 energy in one second, target or not") {
	const int32_t rate = testCase.StepsPerSecond();
	Fixture f(rate);
	f.Add(1, At(0, 0));
	f.Add(2, At(2, 2));
	SetPulse(f.state, 1, true);
	f.world.ready = false;
	for (int32_t s = 0; s < rate; ++s) f.Run(s);
	KT1_CHECK(f.paid == 0);                                      // fitted, not fired: nothing to pay
	f.world.ready = true;
	f.Run(rate);
	KT1_CHECK(f.world.paralyze.count(2) == 1);                   // the first one with nothing paid before it
	f.world.units[2].pos[0] = 800;                               // out of reach: the charge goes on
	for (int32_t s = 1; s < rate / 2; ++s) f.Run(rate + s);
	KT1_CHECK(std::fabs(f.paid - 100.0f) < 0.1f);
	for (int32_t s = rate / 2; s < 8 * rate; ++s) f.Run(rate + s);
	KT1_CHECK(std::fabs(f.paid - 200.0f) < 0.1f);                // once, not for each reload
	KT1_CHECK(f.state.pulseCharging.Size() == 0);
}

KT1_CASE("TMR-PULSE-STALL", "beside others at 75 % supply the next pulse waits until its ten ticks are paid in full, and none comes without energy") {
	Fixture f;                                                   // 10 steps a second
	f.Add(1, At(0, 0));
	f.Add(2, At(2, 2));
	SetPulse(f.state, 1, true);
	f.share = 0.75f;                                             // PARITY:faf-re CEconomyEvent.cpp:714: 13 steps a tick, 130 in all; the reload is 50
	f.Run(0);
	f.world.paralyze.clear();
	int32_t next = NONE;
	for (int32_t s = 1; s < 170 && next == NONE; ++s) { f.Run(s); if (f.world.paralyze.count(2) != 0) next = s; }
	KT1_CHECK(next >= 129 && next <= 131);
	f.share = 0;
	f.world.paralyze.clear();
	const float before = f.paid;
	for (int32_t s = next + 1; s < next + 400; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.empty() && f.paid == before);
}

KT1_CASE("TMR-PULSE-ENERGY-SAVE", "a pulse's charge goes on after a load, and when the upgrade is taken off") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(2, 2));
	SetPulse(f.state, 1, true);
	for (int32_t s = 0; s < 4; ++s) f.Run(s);                    // 80 of 200
	Writer w;
	Save(f.state, w);
	const std::string bytes = w.Bytes();
	Fixture g;
	g.world.units = f.world.units;
	Reader r(bytes);
	KT1_CHECK(Load(g.state, g.cx, r) && r.Ok() && r.AtEnd());
	KT1_CHECK(g.state.pulseCharging.Contains(1));
	SetPulse(g.state, 1, false);
	for (int32_t s = 4; s < 40; ++s) g.Run(s);
	KT1_CHECK(std::fabs(g.paid - 120.0f) < 0.1f);
	TimedUnitDestroyed(f.state, 1);
	KT1_CHECK(f.state.pulseCharging.Size() == 0);
}

KT1_CASE("TMR-PULSE-REST-SAVE", "a tick of the pulse's charge paid in part goes on after a load: the next pulse comes at the same step") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(2, 2));
	SetPulse(f.state, 1, true);
	f.share = 0.75f;
	const auto slot = f.state.units.index.SlotOf(1);
	int32_t s = 0;
	for (; s < 20; ++s) f.Run(s);
	KT1_CHECK(f.state.pulseRest[slot] > 0);                      // in the middle of a tick
	Writer w;
	Save(f.state, w);
	const std::string bytes = w.Bytes();
	Fixture g;
	g.share = f.share;
	g.paid = f.paid;
	g.world = f.world;
	g.world.state = &g.state;
	Reader r(bytes);
	KT1_CHECK(Load(g.state, g.cx, r) && r.Ok() && r.AtEnd());
	KT1_CHECK_EQ(g.state.pulseRest[g.state.units.index.SlotOf(1)], f.state.pulseRest[slot]);
	f.world.paralyze.clear();
	g.world.paralyze.clear();
	int32_t next = NONE;
	for (; s < 200 && next == NONE; ++s) {
		f.Run(s);
		g.Run(s);
		KT1_CHECK(f.world.paralyze == g.world.paralyze && f.paid == g.paid);
		if (f.world.paralyze.count(2) != 0) next = s;
	}
	KT1_CHECK(next > 100);
}
