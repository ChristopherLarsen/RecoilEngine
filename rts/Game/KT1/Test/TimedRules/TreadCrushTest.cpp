/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: tread crushing (REQ CMB-017 v3), engine-free. Fixture values are invented (DESIGN):
// a tread crusher of amount 100, radius 10 elmos, a pulse every 5 steps and a body radius of 20, so with its
// velocity along +X its four contact points (the corners, centre +/- heading and +/- perpendicular at 0.8 x
// the radius) sit at (+/-16, +/-16).

#include "../KT1Test.h"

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
	struct FeatHit { float x, z, r, damage; int32_t attacker; };
	std::vector<FeatHit> featureHits;
	void DamageFeaturesInCylinder(float x, float z, float r, float d, int32_t a) override { featureHits.push_back({x, z, r, d, a}); }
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

TimedDefs Defs() {
	TimedDefs d;
	d.units.resize(3);
	d.units[TREAD].treadAmount = 100.0f;
	d.units[TREAD].treadRadiusElmos = 10.0f;
	d.units[TREAD].treadPulseSteps = 5;
	return d;
}

struct Fixture {
	Fixture() : defs(Defs()), params(MakeTimedParams(config, 30)), cx{defs, params} {
		state.Init(64, config);
		world.state = &state;
	}
	void Add(int32_t id, FakeUnit u) { world.units[id] = u; TimedUnitCreated(state, cx, id, u.def); }
	void Run(int32_t step) { RunTreadCrush(state, cx, step, world); }
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

FakeUnit At(float x, float z, int32_t team, int32_t def = PLAIN) {
	FakeUnit u;
	u.pos[0] = x; u.pos[2] = z; u.team = team; u.def = def;
	return u;
}

FakeUnit Crusher() {
	FakeUnit u = At(0, 0, 0, TREAD);
	u.vel[0] = 1;
	u.radius = 20;
	return u;
}

int Hits(const FakeWorld& w, int32_t unit) {
	int n = 0;
	for (const FakeWorld::Dam& d : w.damaged) if (d.unit == unit) ++n;
	return n;
}

} // namespace

KT1_CASE("TMR-TREAD-1", "a moving tread crusher pulses its corner points every pulseSteps steps: the enemy at a corner takes the amount at step 0 and again at step 5, the victim at its centre never; stationary stops the pulses and moving again fires at once") {
	Fixture f;
	f.Add(1, Crusher());
	f.Add(2, At(16, 16, 2));                 // on a corner point
	f.Add(3, At(0, 0, 2));                   // at the centre, 16+ elmos from every point
	f.Run(0);
	KT1_CHECK_EQ(Hits(f.world, 2), 1);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 1);
	KT1_CHECK(std::fabs(f.world.damaged[0].damage - 100.0f) < 1e-6f);
	KT1_CHECK_EQ(f.world.damaged[0].attacker, 1);
	for (int32_t step = 1; step <= 4; ++step) f.Run(step);
	KT1_CHECK_EQ(Hits(f.world, 2), 1);       // nothing between pulses
	f.Run(5);
	KT1_CHECK_EQ(Hits(f.world, 2), 2);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	f.world.units[1].vel[0] = 0;             // stationary: no pulses, and the due resets to now
	f.Run(6);
	f.Run(7);
	KT1_CHECK_EQ(Hits(f.world, 2), 2);
	f.world.units[1].vel[0] = 1;             // moving again: fires at once, not at the old due (step 10)
	f.Run(8);
	KT1_CHECK_EQ(Hits(f.world, 2), 3);
	KT1_CHECK_EQ(f.world.damaged.back().attacker, 1);
	f.Run(12);
	KT1_CHECK_EQ(Hits(f.world, 2), 3);       // the next pulse is a full interval later
	f.Run(13);
	KT1_CHECK_EQ(Hits(f.world, 2), 4);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
}

KT1_CASE("TMR-TREAD-2", "at a pulse: itself, allies, the air, the dead, Experimental armour and outside the radius are spared; neutral counts as an enemy, the edge takes full damage, two covering points hit twice, and Damage off stands the pulse down with no armour lookup") {
	Fixture f;
	f.Add(1, Crusher());
	f.Add(2, At(16, 16, 2));                 // on a corner point
	f.Add(3, At(26, 16, 2));                 // on the edge of the point at (16, 16): full damage
	f.Add(4, At(27, 16, 2));                 // outside the radius (11 from the point)
	f.Add(5, At(16, 16, 1));                 // allied team, at the point itself
	FakeUnit air = At(16, 16, 2); air.air = true; f.Add(6, air);
	f.Add(7, At(16, 16, 2, EXPERIMENTAL));   // Experimental armour: immune
	FakeUnit neu = At(16, 16, 0); neu.neutral = true; f.Add(8, neu);
	FakeUnit dead = At(16, 16, 2); dead.dead = true; f.Add(9, dead);
	f.world.armour[EXPERIMENTAL] = 0.0f;
	f.Run(0);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 3);
	KT1_CHECK_EQ(f.world.damaged[0].unit, 2);          // id order
	KT1_CHECK_EQ(f.world.damaged[1].unit, 3);
	KT1_CHECK_EQ(f.world.damaged[2].unit, 8);
	KT1_CHECK(std::fabs(f.world.damaged[1].damage - 100.0f) < 1e-6f);   // the edge: no falloff
	KT1_CHECK_EQ(f.world.damaged[0].attacker, 1);
	KT1_CHECK_EQ(Hits(f.world, 1), 0);       // itself
	KT1_CHECK_EQ(Hits(f.world, 4), 0);
	KT1_CHECK_EQ(Hits(f.world, 5), 0);
	KT1_CHECK_EQ(Hits(f.world, 6), 0);
	KT1_CHECK_EQ(Hits(f.world, 7), 0);
	KT1_CHECK_EQ(Hits(f.world, 9), 0);
	KT1_CHECK(!f.world.armourTypes.empty());
	KT1_CHECK(f.world.armourTypes.back() == "quake");
	// a victim covered by two points takes two hits per pulse (lua/defaultcomponents.lua:567-569): widen the radius so (16, 0) lies within both front points
	f.defs.units[TREAD].treadRadiusElmos = 20.0f;
	f.Add(10, At(16, 0, 2));
	f.Run(5);
	KT1_CHECK_EQ(Hits(f.world, 10), 2);
	KT1_CHECK_EQ(Hits(f.world, 2), 2);
	// Damage off: the pulse stands down, no damage and no armour lookup, and the pulse is consumed
	f.world.damageLive = false;
	f.world.armourTypes.clear();
	const int hits2 = Hits(f.world, 2);
	const size_t damaged = f.world.damaged.size();
	f.Run(10);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), static_cast<int>(damaged));
	KT1_CHECK_EQ(Hits(f.world, 2), hits2);
	KT1_CHECK(f.world.armourTypes.empty());
	f.world.damageLive = true;
	f.Run(15);
	KT1_CHECK_EQ(Hits(f.world, 2), hits2 + 1);
}

KT1_CASE("TMR-TREAD-3", "a unit that is no tread crusher never fires and a destroyed tread crusher stops at once; a save keeps the step of the next pulse (DS-000256), so a load brings no early pulse") {
	Fixture f;
	FakeUnit plain = At(0, 100, 0, PLAIN); plain.vel[0] = 1; plain.radius = 20; f.Add(1, plain);   // moving, but no tread crusher
	f.Add(2, Crusher());
	f.Add(3, At(16, 116, 2));                // where the plain unit's corner would sit
	f.Add(4, At(16, 16, 2));                 // on the tread crusher's corner
	f.Run(0);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	KT1_CHECK_EQ(Hits(f.world, 4), 1);       // the tread crusher fires
	KT1_CHECK(f.state.treadCrushers.Contains(2));
	KT1_CHECK(!f.state.treadCrushers.Contains(1));
	f.world.units.erase(2);
	TimedUnitDestroyed(f.state, 2);
	KT1_CHECK(!f.state.treadCrushers.Contains(2));
	f.Run(5);
	f.Run(10);
	KT1_CHECK_EQ(Hits(f.world, 4), 1);       // never again
	KT1_CHECK_EQ(Hits(f.world, 3), 0);

	Fixture g;
	g.Add(1, Crusher());
	g.Add(2, At(16, 16, 2));
	g.Run(0);                                // fires; the next pulse would be step 5
	KT1_CHECK_EQ(Hits(g.world, 2), 1);
	Writer out;
	Save(g.state, out);
	const std::string bytes = out.Bytes();

	Fixture h;
	h.Add(1, Crusher());
	h.Add(2, At(16, 16, 2));
	Reader in(bytes);
	KT1_CHECK(Load(h.state, h.cx, in) && in.Ok() && in.AtEnd());
	KT1_CHECK(h.state.treadCrushers.Contains(1));
	const auto slot = h.state.units.index.SlotOf(1);
	KT1_CHECK_EQ(h.state.treadDueStep[slot], 5);          // DS-000256: the pulse's step is kept
	for (int32_t step = 1; step <= 4; ++step) h.Run(step);
	KT1_CHECK_EQ(Hits(h.world, 2), 0);       // no early pulse from the load
	h.Run(5);                                // the step of the unbroken run
	KT1_CHECK_EQ(Hits(h.world, 2), 1);
	KT1_CHECK_EQ(h.world.damaged[0].attacker, 1);
	KT1_CHECK(std::fabs(h.world.damaged[0].damage - 100.0f) < 1e-6f);
}

KT1_CASE("TMR-TREAD-WRECKS", "each pulse damages features (wrecks) at every corner point with the tread amount and the crusher as attacker, as the original DamageArea per wheel bone; none between pulses") {
	Fixture f;
	f.Add(1, Crusher());
	f.Run(0);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 4);
	for (const FakeWorld::FeatHit& h : f.world.featureHits) {
		KT1_CHECK(std::fabs(std::fabs(h.x) - 16.0f) < 1e-4f && std::fabs(std::fabs(h.z) - 16.0f) < 1e-4f);
		KT1_CHECK(std::fabs(h.r - 10.0f) < 1e-6f && std::fabs(h.damage - 100.0f) < 1e-6f && h.attacker == 1);
	}
	f.Run(1);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 4);
	f.Run(5);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 8);
}
