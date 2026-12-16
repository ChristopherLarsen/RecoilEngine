/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core cases, port 13-094: the stun pulse that grows in slices. Fixture positions are invented (DESIGN);
// the slice values are the config defaults (PARITY:G0-CMD, slice timing PLACEHOLDER).

#include "../KT1Test.h"

#include "Game/KT1/Core/TimedRules/StunPulse.h"
#include "Game/KT1/Core/TimedRules/TimedSave.h"
#include "Game/KT1/Core/TimedRules/TimedState.h"

#include <cmath>
#include <map>
#include <string>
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
	void RequestEnergy(int32_t, float, int32_t, int32_t) override {}
	void Show(const ChargeProgress&) override {}
	void Show(const ChargeFired&) override {}
};

struct Fixture {
	Fixture() : defs(Defs()), params(MakeTimedParams(config, 10)), cx{defs, params} {
		state.Init(64, config);
		world.state = &state;
	}
	static TimedDefs Defs() { TimedDefs d; d.units.resize(3); return d; }
	void Add(int32_t id, FakeUnit u) { world.units[id] = u; TimedUnitCreated(state, cx, id, u.def); }
	void Run(int32_t step) { RunPulses(state, cx, step, world); }
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

FakeUnit At(float x, int32_t team) { FakeUnit u; u.pos[0] = x; u.team = team; return u; }

} // namespace

KT1_CASE("TMR-PULSE-1", "slice radii grow 3.5 elmos a slice to a reach of 35; nearer slices stun longer (3.6 s first, 0.45 s last)") {
	const StunPulseConfig c;
	KT1_CHECK(std::fabs(SliceRadius(c, 1) - 3.5f) < 1e-5f);
	KT1_CHECK(std::fabs(PulseReach(c) - 35.0f) < 1e-4f);
	KT1_CHECK(std::fabs(SliceSeconds(c, 1) - 3.6f) < 1e-5f);
	KT1_CHECK(std::fabs(SliceSeconds(c, 10) - 0.45f) < 1e-5f);
	KT1_CHECK_EQ(SliceFrame(c, 100, 1), 100);
	KT1_CHECK_EQ(SliceFrame(c, 100, 3), 110);
}

KT1_CASE("TMR-PULSE-2", "a slice hits inside its radius only, and not a protected unit") {
	const StunPulseConfig c;
	KT1_CHECK(SliceHits(c, 2, 49.0f, 0, 0));
	KT1_CHECK(!SliceHits(c, 1, 49.0f, 0, 0));
	KT1_CHECK(!SliceHits(c, 2, 1.0f, 10, 11));
	KT1_CHECK(SliceHits(c, 2, 1.0f, 11, 11));
	KT1_CHECK(!SliceHits(c, 11, 1.0f, 0, 0));
}

KT1_CASE("TMR-PULSE-3", "a pulser fires only with an enemy in reach; each enemy is stunned once per pulse; allies and air are spared; it reloads in 50 steps") {
	Fixture f;
	f.Add(1, At(0, 0));
	f.Add(2, At(5, 2));      // enemy, slice 2
	f.Add(3, At(30, 2));     // enemy, slice 9
	f.Add(4, At(3, 1));      // ally
	FakeUnit air = At(2, 2); air.air = true; f.Add(5, air);
	SetPulse(f.state, 1, true);
	for (int32_t s = 0; s < 50; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
	KT1_CHECK(f.world.paralyze.count(3) == 1);
	KT1_CHECK(f.world.paralyze.count(4) == 0);
	KT1_CHECK(f.world.paralyze.count(5) == 0);
	f.world.paralyze.clear();
	f.world.units[2].pos[0] = 100; f.world.units[3].pos[0] = 100;
	for (int32_t s = 50; s < 120; ++s) f.Run(s);
	KT1_CHECK(f.world.paralyze.empty());       // nobody in reach: no pulse
	f.world.units[2].pos[0] = 5;
	f.Run(120);
	KT1_CHECK(f.world.paralyze.count(2) == 0);  // slice 1 covers 3.5 only
	f.Run(125);
	KT1_CHECK(f.world.paralyze.count(2) == 1);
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
	f.Add(3, At(30, 2));
	SetPulse(f.state, 1, true);
	f.Run(0);
	Writer w;
	Save(f.state, w);
	Fixture g;
	g.Add(1, At(0, 0));
	g.Add(3, At(30, 2));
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
