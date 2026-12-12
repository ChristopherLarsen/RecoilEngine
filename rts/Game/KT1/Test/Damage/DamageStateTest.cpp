/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/DamageState.h (step S21), engine-free: cmb_damage.lua and cmb_impact_patterns.lua as the Lua has them.
// Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/DamageState.h"

#include <array>
#include <cmath>
#include <map>
#include <vector>

using namespace KT1::Core::Damage;

namespace {

constexpr int32_t RIFLE = 0, BOMB = 1, FIRE = 2, TWO = 3, TORP = 4, PLAIN = 5, ADOT = 6;   // weapon defs
constexpr int32_t DOTAREA = 7, DOTPOINT = 8, DOTBOMB = 9;                                  // the baked DoT weapons (07-012)
constexpr int32_t TANK = 0, WALL = 1, ROCK = 2;                                  // unit defs: profiled, unprofiled, not damageable

struct FakeUnit { int32_t team = 0; float hp = 100, maxHp = 100; float pos[3] = {}; bool dead = false; };

struct FakeWorld : World {
	std::map<int32_t, FakeUnit> units;
	std::vector<int32_t> ally0 = {0, 1};          // teams 0 and 1 allied
	bool truce = false;
	struct Add { int32_t unit; float amount; int32_t attacker; int32_t wd; };
	std::vector<Add> adds;
	std::vector<DotTick> ticks;
	struct Follow { int32_t wd; float pos[3]; float radius, amount; int32_t attacker; };
	std::vector<Follow> follows;
	int hitFx = 0;
	std::map<int32_t, std::array<float, 3>> proPos;
	int32_t nextId = 100;
	std::vector<int32_t> spawned, deleted, burst;
	DamageState* state = nullptr;
	const DamageDefs* defs = nullptr;
	std::map<int32_t, int32_t> unitDef;
	std::vector<int32_t> beside;

	int32_t UnitDefOf(int32_t u) override { return unitDef.count(u) ? unitDef[u] : NONE; }
	void WallsBeside(int32_t, std::vector<int32_t>& out) override { out = beside; }

	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	bool Allied(int32_t a, int32_t b) override {
		auto in = [&](int32_t t) { for (int32_t x : ally0) if (x == t) return true; return false; };
		return a == b || (in(a) && in(b));
	}
	bool Truce(int32_t, int32_t) override { return truce; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override {
		if (!units.count(u)) return false;
		for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i];
		return true;
	}
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		for (auto& [id, u] : units) {
			const float dx = u.pos[0] - p[0], dy = u.pos[1] - p[1], dz = u.pos[2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(id);
		}
	}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void AddDamage(int32_t u, float amount, int32_t attacker, int32_t wd) override { adds.push_back({u, amount, attacker, wd}); }
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick& t) override { ticks.push_back(t); }
	void FollowUpShield(int32_t wd, const float (&p)[3], float r, float amount, int32_t attacker) override {
		follows.push_back({wd, {p[0], p[1], p[2]}, r, amount, attacker});
	}
	void HitEffect(int32_t, const float (&)[3]) override { hitFx += 1; }
	bool ProjectilePosition(int32_t p, float (&out)[3]) override {
		auto it = proPos.find(p);
		if (it == proPos.end()) return false;
		for (int i = 0; i < 3; ++i) out[i] = it->second[i];
		return true;
	}
	void ProjectileVelocity(int32_t, float (&v)[3]) override { v[0] = 1; v[1] = -1; v[2] = 0; }
	ProjectileAim Aim(int32_t) override { ProjectileAim a; a.present = true; a.id = 7; return a; }
	int32_t SpawnChild(int32_t wd, const float (&)[3], const float (&)[3], int32_t owner, int32_t) override {
		const int32_t id = nextId++;
		spawned.push_back(id);
		if (state && defs) ProjectileCreated(*state, *defs, id, owner, wd);   // the engine calls ProjectileCreated inside the spawn
		return id;
	}
	void SetAim(int32_t, const ProjectileAim&) override {}
	bool SetWeave(int32_t, float, int32_t) override { return true; }
	void DeleteProjectile(int32_t p) override { deleted.push_back(p); }
	void BurstProjectile(int32_t p) override { burst.push_back(p); }
};

DamageDefs Defs() {
	DamageDefs d;
	d.weapons.resize(10);
	WeaponRules& rifle = d.weapons[RIFLE];
	rifle.rules = true; rifle.damage = 10; rifle.initial = 5;
	WeaponRules& bomb = d.weapons[BOMB];
	bomb.rules = true; bomb.damage = 40; bomb.initial = 10; bomb.aoe = 48; bomb.radius = 48; bomb.splashRadiusMu = 6;
	WeaponRules& fire = d.weapons[FIRE];
	fire.rules = true; fire.damage = 8; fire.patternDamage = 8; fire.pattern = Pattern::Incendiary; fire.patternDot = true;
	fire.dotTime = 2; fire.dotPulses = 5; fire.radius = 16;
	WeaponRules& two = d.weapons[TWO];
	two.pattern = Pattern::TwoStage; two.patternDamage = 100; two.radius = 20; two.hasHitEffect = true;
	WeaponRules& torp = d.weapons[TORP];
	torp.split = true; torp.splitCount = 3; torp.selfDestructS = 1;
	WeaponRules& plain = d.weapons[PLAIN];
	plain.rules = true; plain.damage = 6; plain.dotTime = 1; plain.dotPulses = 3;
	WeaponRules& adot = d.weapons[ADOT];
	adot.rules = true; adot.damage = 10; adot.initial = 30; adot.radius = 24; adot.dotTime = 2; adot.dotPulses = 5;
	WeaponRules& dotarea = d.weapons[DOTAREA];   // Miasma-like area artillery: 578 in 2.27 over 0.83 s, 5 pulses, friendly fire
	dotarea.rules = WeaponRuled(false, 0.83f, 5, 0);
	dotarea.damage = 578; dotarea.radius = 2.27f; dotarea.aoe = 2.27f; dotarea.dotTime = 0.83f; dotarea.dotPulses = 5;
	dotarea.friendlyFire = true;
	WeaponRules& dotpoint = d.weapons[DOTPOINT];   // point control with pulses: 957, no radius, 4 pulses over 1.5 s
	dotpoint.rules = WeaponRuled(false, 1.5f, 4, 0);
	dotpoint.damage = 957; dotpoint.dotTime = 1.5f; dotpoint.dotPulses = 4;
	WeaponRules& dotbomb = d.weapons[DOTBOMB];   // napalm-bomb-like: 4.63 + 43.3 initial in 3.06 over 3.67 s, 10 pulses, friendly fire
	dotbomb.rules = WeaponRuled(false, 3.67f, 10, 43.3f);
	dotbomb.damage = 4.63f; dotbomb.initial = 43.3f; dotbomb.radius = 3.06f; dotbomb.aoe = 3.06f;
	dotbomb.dotTime = 3.67f; dotbomb.dotPulses = 10;
	dotbomb.friendlyFire = true;
	d.units.resize(3);
	d.units[TANK].profiled = true;
	d.units[ROCK].damageable = false;
	return d;
}

DamageParams Params(int sps) {
	DamageConfig c;
	c.death_threshold = 2;
	c.two_stage_first_fraction = 0.25f; c.two_stage_second_fraction = 0.75f; c.two_stage_second_delay_s = 1.5f;
	return MakeParams(c, sps);
}

Hit H(int32_t unit, int32_t def, int32_t team, float dmg, int32_t wd, int32_t pro, int32_t attacker) {
	Hit h;
	h.unit = unit; h.unitDef = def; h.unitTeam = team; h.damage = dmg; h.weaponDef = wd; h.projectile = pro; h.attacker = attacker;
	return h;
}

// the chain as the handler runs it for these two layers: cmb_damage, then cmb_impact_patterns on its answer
HitResult Chain(DamageState& s, const DamageDefs& d, const DamageParams& p, const Hit& h, int32_t step, World& w) {
	return PatternRules(s, d, p, h, DamageRules(s, d, p, h, step, w));
}

} // namespace

KT1_CASE("DMG-CMB-008-R1", "a unit that is not damageable takes nothing") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {};
	const HitResult r = Chain(s, d, Params(30), H(1, ROCK, 0, 50, RIFLE, 9, NONE), 0, w);
	KT1_CHECK_EQ(r.damage, 0.0f);
	KT1_CHECK(r.rules & RULE_UNDAMAGEABLE);
}

KT1_CASE("DMG-TRUCE", "during the opening truce a hit with an attacker does nothing") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[2] = {}; w.units[2].team = 3; w.truce = true;
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 9, 2), 0, w).damage, 0.0f);
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 9, NONE), 0, w).damage, 50.0f + 5.0f);   // no attacker: no truce test
}

KT1_CASE("DMG-WALL-SPILL", "a hit on a wall passes a share to the walls beside it, once") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	d.units[WALL].kind = KIND_WALL;
	DamageParams p = Params(30);
	p.wallSpill = 0.5f;
	w.units[1] = {}; w.units[2] = {}; w.units[3] = {};
	w.beside = {2, 3};
	Chain(s, d, p, H(1, WALL, 0, 40, RIFLE, 9, NONE), 0, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 2);
	KT1_CHECK_EQ(w.adds[0].amount, 0.5f * 45.0f);
	KT1_CHECK(!s.inSpill);
	s.inSpill = true;
	Chain(s, d, p, H(2, WALL, 0, 20, RIFLE, 10, NONE), 0, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 2);
}

KT1_CASE("DMG-BOMBER-OWN", "a strategic bomber takes nothing from its own team's strategic bombers") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	d.units[TANK].kind = KIND_STRATEGIC_BOMBER;
	d.weapons[RIFLE].friendlyFire = true;
	w.units[1] = {}; w.units[2] = {};
	w.unitDef[2] = TANK;
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 9, 2), 0, w).damage, 0.0f);
	w.units[2].team = 3;
	KT1_CHECK(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 10, 2), 0, w).damage > 0);
}

KT1_CASE("DMG-CMB-006-R2", "an allied attacker's hit is refused unless the weapon has friendly fire; the firer itself is not refused") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[2] = {}; w.units[2].team = 1;
	KT1_CHECK(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 9, 2), 0, w).rules & RULE_FRIENDLY);
	KT1_CHECK(!(Chain(s, d, Params(30), H(2, TANK, 1, 50, RIFLE, 10, 2), 0, w).rules & RULE_FRIENDLY));   // attacker == unit
	d.weapons[RIFLE].friendlyFire = true;
	KT1_CHECK(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 11, 2), 0, w).damage > 0);
}

KT1_CASE("DMG-CMB-006-R5", "a point shot adds its initial damage on the first hit only; an area shot once per unit") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[2] = {};
	w.units[1].hp = w.units[2].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 10, RIFLE, 9, NONE), 0, w).damage, 15.0f);
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 10, RIFLE, 9, NONE), 0, w).damage, 10.0f);
	ProjectileDestroyed(s, 9);                                                  // kept: the explosion's delayed hits still arrive
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 10, RIFLE, 9, NONE), 0, w).damage, 10.0f);
	ProjectileCreated(s, d, 9, 0, RIFLE);                                       // a new projectile under the id: forgotten
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 10, RIFLE, 9, NONE), 0, w).damage, 15.0f);
	s.inSplash = true;                                                          // the bomb's own area hit: damage + initial already
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 50, BOMB, 20, NONE), 0, w).damage, 50.0f);
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(2, TANK, 0, 50, BOMB, 20, NONE), 0, w).damage, 50.0f);
	s.inSplash = false;
}

KT1_CASE("DMG-SPLASH-DROP", "a window bomb's engine hit is dropped; its own area hit gives the full hit to units within the radius, edge inside, not the attacker") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	KT1_CHECK(Chain(s, d, p, H(1, TANK, 0, 40, BOMB, 20, NONE), 0, w).rules & RULE_SPLASH_DROP);
	w.units[1] = {}; w.units[1].pos[0] = 48;                                    // 6 map units: on the edge
	w.units[2] = {}; w.units[2].pos[0] = 48.5f;                                 // just outside
	w.units[3] = {}; w.units[3].pos[2] = -8;                                    // inside, the attacker
	w.units[4] = {};                                                            // at the centre
	const float c[3] = {0, 0, 0};
	KT1_CHECK_EQ(SplashExplosion(s, d, p, BOMB, c, 3, w), 2);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 2);
	KT1_CHECK_EQ(w.adds[0].amount, 50.0f);
	KT1_CHECK(!s.inSplash);
}

KT1_RATE_CASE("DMG-CMB-006-R6", "damage over time: pulses - 1 more hits spaced over the time; a single target stops when gone") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	w.units[1] = {}; w.units[1].hp = 1000;
	Chain(s, d, p, H(1, TANK, 0, 6, PLAIN, 9, NONE), 0, w);
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 2);
	KT1_CHECK_EQ(s.dots[0].atStep, static_cast<int32_t>(std::floor(0.5f * sps + 0.5f)));   // gap 1 s / 2
	KT1_CHECK_EQ(s.dots[1].atStep, sps);
	RunDotPulses(s, d, sps / 2, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);
	w.units[1].dead = true;
	RunDotPulses(s, d, sps, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);                           // gone: no more damage
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 2);                          // the look still ticks
	KT1_CHECK(s.dots.empty());
}

KT1_RATE_CASE("DMG-CMB-006-V5-R6", "an area shot's pulses: centred on its impact point, once for all its hits, each a blast of its own for the bubbles") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	w.units[1] = {}; w.units[1].hp = 1000; w.units[1].pos[0] = 20;            // inside the radius (24) of the impact at 0
	const float at[3] = {0, 0, 0};
	ExplosionAt(s, d, ADOT, 9, at);
	KT1_CHECK_EQ(Chain(s, d, p, H(1, TANK, 0, 10, ADOT, 9, NONE), 0, w).damage, 40.0f);
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 4);
	KT1_CHECK_EQ(s.dots[0].pos[0], 0.0f);                                       // the impact point, not the unit
	ProjectileDestroyed(s, 9);
	w.units[3] = {}; w.units[3].hp = 1000; w.units[3].pos[0] = -20;
	KT1_CHECK_EQ(Chain(s, d, p, H(3, TANK, 0, 10, ADOT, 9, NONE), 1, w).damage, 40.0f);   // the engine's later hit: its initial, no second stream
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 4);
	w.units[2] = {}; w.units[2].hp = 1000; w.units[2].pos[0] = 30;            // beyond the radius from the impact (within it from unit 1)
	w.units[4] = {}; w.units[4].hp = 1000; w.units[4].pos[0] = 24;            // v5 R2: at the radius, as the first hit
	w.units[5] = {}; w.units[5].hp = 1000; w.units[5].pos[1] = 100;           // far above the impact
	RunDotPulses(s, d, s.dots[0].atStep, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 3);                          // units 1, 3 and 4, not 2 or 5
	for (const auto& a : w.adds) KT1_CHECK(a.unit != 2 && a.unit != 5 && a.amount == 10.0f);
	KT1_CHECK_EQ(FirstHitAmount(d, p, ADOT, 10), 40.0f);                        // CMB-010 R8: a bubble absorbs from the first hit's amount
	KT1_CHECK_EQ(FirstHitAmount(d, p, TWO, 100), 100 * p.twoStageFirst);
	KT1_CHECK_EQ(FirstHitAmount(d, p, RIFLE, 7), 7.0f);
	KT1_CHECK_EQ(static_cast<int>(w.follows.size()), 1);
	KT1_CHECK(w.follows[0].wd == ADOT && w.follows[0].pos[0] == 0.0f && w.follows[0].radius == 24.0f && w.follows[0].amount == 10.0f);
	const float at2[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at2, NONE, 10));
	RunPatternPulses(s, d, s.stages[0].atStep, w);
	KT1_CHECK_EQ(static_cast<int>(w.follows.size()), 2);                       // a later stage: a blast of its own too
	KT1_CHECK(w.follows[1].wd == TWO && w.follows[1].amount == 75.0f && w.follows[1].radius == 20.0f);
}

KT1_RATE_CASE("DMG-DOT-AREA", "area DoT (578/2.27/5/0.83): immediate hit, 4 pulses at the impact centre, a late entrant is hit and the attacker is not") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	const float centre[3] = {10, 0, 10};
	w.units[1] = {}; w.units[1].hp = 10000; w.units[1].pos[0] = 11; w.units[1].pos[2] = 10;   // inside the radius
	w.units[2] = {}; w.units[2].hp = 10000; w.units[2].pos[0] = 10; w.units[2].pos[2] = 10;   // the attacker, at the centre
	ExplosionAt(s, d, DOTAREA, 9, centre);
	KT1_CHECK_EQ(Chain(s, d, p, H(1, TANK, 0, 578, DOTAREA, 9, 2), 0, w).damage, 578.0f);   // the immediate hit
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 4);                                        // pulses - 1 more
	const float gap = 0.83f / 4.0f;
	int32_t at[4] = {};
	for (int i = 1; i <= 4; ++i) {
		at[i - 1] = s.dots[i - 1].atStep;
		KT1_CHECK_EQ(at[i - 1], static_cast<int32_t>(std::floor(static_cast<float>(i) * gap * sps + 0.5f)));
		KT1_CHECK(s.dots[i - 1].area && s.dots[i - 1].attacker == 2 && s.dots[i - 1].amount == 578.0f);
		KT1_CHECK_EQ(s.dots[i - 1].pos[0], centre[0]);                                       // the impact point, not the victim
		KT1_CHECK_EQ(s.dots[i - 1].pos[2], centre[2]);
	}
	w.units[3] = {}; w.units[3].hp = 10000; w.units[3].pos[0] = 12; w.units[3].pos[2] = 10;   // a late entrant, inside
	w.units[4] = {}; w.units[4].hp = 10000; w.units[4].pos[0] = 13; w.units[4].pos[2] = 10;   // outside the radius
	RunDotPulses(s, d, at[0] - 1, w);
	KT1_CHECK(w.adds.empty() && w.ticks.empty());
	RunDotPulses(s, d, at[3], w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 8);                                        // units 1 and 3, four pulses
	for (const auto& a : w.adds) KT1_CHECK((a.unit == 1 || a.unit == 3) && a.amount == 578.0f);
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 4);                                       // one DotTick per pulse
	for (const auto& t : w.ticks) KT1_CHECK(t.unit == NONE && t.pos[0] == centre[0] && t.pos[2] == centre[2] && t.radius == 2.27f);
	KT1_CHECK(s.dots.empty());
}

KT1_RATE_CASE("DMG-DOT-POINT", "point DoT (957, radius 0): pulses follow the unit and stop when it dies; one pulse or no time schedules none") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	w.units[1] = {}; w.units[1].hp = 10000;
	w.units[2] = {}; w.units[2].team = 3;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, TANK, 0, 957, DOTPOINT, 9, 2), 0, w).damage, 957.0f);
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 3);                                        // pulses - 1 more
	const float gap = 1.5f / 3.0f;
	int32_t at[3] = {};
	for (int i = 1; i <= 3; ++i) {
		at[i - 1] = s.dots[i - 1].atStep;
		KT1_CHECK_EQ(at[i - 1], static_cast<int32_t>(std::floor(static_cast<float>(i) * gap * sps + 0.5f)));
		KT1_CHECK(!s.dots[i - 1].area && s.dots[i - 1].unit == 1 && s.dots[i - 1].amount == 957.0f);
	}
	w.units[1].pos[0] = 100;                                                                 // moved far: the pulses follow the unit
	RunDotPulses(s, d, at[0], w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);
	KT1_CHECK(w.adds[0].unit == 1 && w.adds[0].amount == 957.0f);
	w.units[1].dead = true;
	RunDotPulses(s, d, at[2], w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);                                        // gone: no more damage
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 3);
	KT1_CHECK(s.dots.empty());
	KT1_CHECK(WeaponRuled(true, 0, 0, 0));                                                   // a scan interval alone
	KT1_CHECK(WeaponRuled(false, 1.5f, 4, 0));                                               // a DoT stream alone
	KT1_CHECK(WeaponRuled(false, 0, 0, 43.3f));                                              // initial damage alone
	KT1_CHECK(!WeaponRuled(false, 0, 0, 0));                                                 // the point control: no DoT keys at all
	KT1_CHECK(!WeaponRuled(false, 1.5f, 1, 0));
	KT1_CHECK(!WeaponRuled(false, 0, 4, 0));
	DamageState s1; s1.Init(64); DamageDefs d1 = Defs(); d1.weapons[DOTPOINT].dotPulses = 1; FakeWorld w1;
	w1.units[1] = {}; w1.units[1].hp = 10000;
	Chain(s1, d1, p, H(1, TANK, 0, 957, DOTPOINT, 9, NONE), 0, w1);
	KT1_CHECK(s1.dots.empty());                                                              // one pulse: nothing scheduled
	DamageState s2; s2.Init(64); DamageDefs d2 = Defs(); d2.weapons[DOTPOINT].dotTime = 0; FakeWorld w2;
	w2.units[1] = {}; w2.units[1].hp = 10000;
	Chain(s2, d2, p, H(1, TANK, 0, 957, DOTPOINT, 9, NONE), 0, w2);
	KT1_CHECK(s2.dots.empty());                                                              // no time: nothing scheduled
}

KT1_RATE_CASE("DMG-DOT-INITIAL", "bomb DoT (4.63 + 43.3 in 3.06 over 3.67 s, 10 pulses): first hit once per unit per projectile, then 9 pulses of 4.63") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	const float centre[3] = {0, 0, 0};
	w.units[1] = {}; w.units[1].hp = 10000; w.units[1].pos[0] = 1;
	w.units[2] = {}; w.units[2].hp = 10000; w.units[2].pos[0] = -2;
	w.units[9] = {}; w.units[9].hp = 10000;                                                  // the attacker, at the centre
	ExplosionAt(s, d, DOTBOMB, 77, centre);
	const HitResult first = Chain(s, d, p, H(1, TANK, 0, 4.63f, DOTBOMB, 77, 9), 0, w);
	KT1_CHECK_EQ(first.damage, 4.63f + 43.3f);                                               // damage + initial, once
	KT1_CHECK(first.rules & RULE_INITIAL);
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 9);                                        // pulses - 1 more
	const HitResult again = Chain(s, d, p, H(1, TANK, 0, 4.63f, DOTBOMB, 77, 9), 0, w);
	KT1_CHECK_EQ(again.damage, 4.63f);                                                       // the same unit again: no initial
	KT1_CHECK(!(again.rules & RULE_INITIAL));
	KT1_CHECK_EQ(Chain(s, d, p, H(2, TANK, 0, 4.63f, DOTBOMB, 77, 9), 0, w).damage, 4.63f + 43.3f);   // another unit: its first hit
	KT1_CHECK_EQ(static_cast<int>(s.dots.size()), 9);                                        // one stream for the shot
	const float gap = 3.67f / 9.0f;
	int32_t last = 0;
	for (int i = 1; i <= 9; ++i) {
		last = s.dots[i - 1].atStep;
		KT1_CHECK_EQ(last, static_cast<int32_t>(std::floor(static_cast<float>(i) * gap * sps + 0.5f)));
		KT1_CHECK(s.dots[i - 1].area && s.dots[i - 1].amount == 4.63f);                      // plain damage, no initial bonus
		KT1_CHECK_EQ(s.dots[i - 1].pos[0], centre[0]);
	}
	KT1_CHECK_EQ(FirstHitAmount(d, p, DOTBOMB, 4.63f), 4.63f + 43.3f);
	RunDotPulses(s, d, last, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 18);                                       // units 1 and 2, nine pulses
	for (const auto& a : w.adds) KT1_CHECK((a.unit == 1 || a.unit == 2) && a.amount == 4.63f);
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 9);
	KT1_CHECK(s.dots.empty());
}

KT1_CASE("DMG-CMB-008-R2", "a hit that leaves less than the threshold kills: at least the health is dealt and the kill is recorded") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[1].hp = 11;
	const HitResult r = Chain(s, d, Params(30), H(1, TANK, 0, 4, RIFLE, 9, NONE), 0, w);   // 4 + 5 initial: 11 - 9 = 2, not below
	KT1_CHECK(!(r.rules & RULE_KILL));
	w.units[1].hp = 10.5f;
	const HitResult k = Chain(s, d, Params(30), H(1, TANK, 0, 9, RIFLE, 10, NONE), 0, w);   // 14: kills
	KT1_CHECK(k.rules & RULE_KILL);
	KT1_CHECK_EQ(k.damage, 14.0f);
	const KillRecord& kr = s.lastKill[s.hurt.SlotOf(1)];
	KT1_CHECK(kr.set);
	KT1_CHECK_EQ(kr.before, 10.5f);
	w.units[2] = {}; w.units[2].hp = 1;
	KT1_CHECK(!(Chain(s, d, Params(30), H(2, WALL, 0, 3, NONE, -1, NONE), 0, w).rules & RULE_KILL));   // unprofiled, no rules weapon
}

KT1_CASE("DMG-CMB-022-R4", "two stage: the engine hit is the first fraction; the second fraction comes later in the same radius with its look") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 100, TWO, 30, NONE), 0, w).damage, 25.0f);
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10));
	KT1_CHECK_EQ(static_cast<int>(s.stages.size()), 1);
	KT1_CHECK_EQ(s.stages[0].atStep, 10 + 45);
	KT1_CHECK_EQ(s.stages[0].amount, 75.0f);
	RunPatternPulses(s, d, 55, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);
	KT1_CHECK_EQ(w.hitFx, 1);
	s.inStage = true;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 75, TWO, -1, NONE), 0, w).damage, 75.0f);   // the second stage is whole
}

KT1_RATE_CASE("DMG-CMB-022-R3", "incendiary: the pattern's pulses at the impact point, to whoever is in the radius then; cmb_damage adds none") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	w.units[1] = {}; w.units[1].hp = 1000;
	Chain(s, d, p, H(1, TANK, 0, 8, FIRE, 40, NONE), 0, w);
	KT1_CHECK(s.dots.empty());
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, FIRE, at, NONE, 0));
	KT1_CHECK_EQ(static_cast<int>(s.stages.size()), 4);
	KT1_CHECK_EQ(s.stages[3].atStep, 2 * sps);
	w.units[1].pos[0] = 30;                                                     // left the radius
	w.units[2] = {};                                                            // entered
	RunPatternPulses(s, d, 2 * sps, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 4);
	for (const auto& a : w.adds) KT1_CHECK_EQ(a.unit, 2);
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 4);
}

KT1_RATE_CASE("DMG-CMB-022-R5", "a torpedo under the surface becomes n children, each 1 / n of a hit; they burst on time") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	const DamageParams p = Params(sps);
	ProjectileCreated(s, d, 50, 1, TORP);
	w.proPos[50][0] = 0; w.proPos[50][1] = 5; w.proPos[50][2] = 0;
	RunSplits(s, d, p, 0, w);
	KT1_CHECK(w.spawned.empty());                                               // above the water
	w.proPos[50][1] = -1;
	RunSplits(s, d, p, 3, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 3);
	KT1_CHECK(s.parents.empty());                                               // a child never splits
	KT1_CHECK_EQ(static_cast<int>(s.children.size()), 3);
	KT1_CHECK_EQ(s.splits, 1);
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 30, TORP, w.spawned[0], NONE), 0, w).damage, 10.0f);
	RunSplits(s, d, p, 3 + sps - 1, w);
	KT1_CHECK(w.burst.empty());
	RunSplits(s, d, p, 3 + sps, w);
	KT1_CHECK_EQ(static_cast<int>(w.burst.size()), 3);
}

KT1_CASE("DMG-WEAVE", "the decaying weave: start, then the steps, then the end values") {
	DamageConfig c;
	c.weave_hold_s = 1; c.weave_start_amplitude_mu = 4; c.weave_step_s = 0.5f; c.weave_end_amplitude_mu = 0.5f; c.weave_end_frequency = 2;
	c.weave_steps = {{3}, {2}};
	const DamageParams p = MakeParams(c, 30);
	WeaponRules wr; wr.splitDecaying = true;
	float a = 0, f = 0;
	SplitWeave(p, wr, 0.5f, a, f); KT1_CHECK_EQ(a, 4.0f);
	SplitWeave(p, wr, 1.2f, a, f); KT1_CHECK_EQ(a, 3.0f);
	SplitWeave(p, wr, 1.6f, a, f); KT1_CHECK_EQ(a, 2.0f);
	SplitWeave(p, wr, 2.1f, a, f); KT1_CHECK_EQ(a, 0.5f); KT1_CHECK_EQ(f, 2.0f);
	wr.splitDecaying = false; wr.childWeaveMu = 1.5f;
	SplitWeave(p, wr, 9, a, f); KT1_CHECK_EQ(a, 1.5f);
}

KT1_CASE("DMG-CMB-007-R2", "armour: a listed class and type multiply; an unlisted type or class counts 1") {
	DamageConfig c;
	c.default_armour_class = "light";
	c.armour = {{"light", {{"kinetic", 1.5f}, {"fire", 0.5f}}}, {"heavy", {{"kinetic", 0.25f}}}};
	ArmourTable t; t.Build(c);
	KT1_CHECK_EQ(t.Mult(t.ClassIndex("heavy"), t.TypeIndex("kinetic")), 0.25f);
	KT1_CHECK_EQ(t.Mult(t.ClassIndex("heavy"), t.TypeIndex("fire")), 1.0f);
	KT1_CHECK_EQ(t.Mult(t.ClassIndex("nobody"), t.TypeIndex("")), 1.5f);       // the default class and type
	KT1_CHECK_EQ(t.TypeIndex("plasma"), NONE);
}

KT1_CASE("DMG-ARMOUR-API", "DamageApi ArmourMult: each def's class against each type is the table's own lookup") {
	DamageConfig c;
	c.default_armour_class = "light";
	c.default_damage_type = "kinetic";
	c.armour = {{"light", {{"kinetic", 1.5f}, {"fire", 0.5f}}}, {"heavy", {{"kinetic", 0.25f}, {"blast", 2.0f}}},
	            {"shell", {}}};
	ArmourTable t; t.Build(c);
	DamageDefs d;
	const char* classes[] = {"light", "heavy", "shell", "nobody"};
	for (const char* cls : classes) { UnitRules u; u.armourClass = t.ClassIndex(cls); d.units.push_back(u); }
	const char* types[] = {"kinetic", "fire", "blast", "plasma", ""};
	for (size_t def = 0; def < d.units.size(); ++def)
		for (const char* ty : types)
			KT1_CHECK_EQ(UnitDefArmourMult(t, d, static_cast<int32_t>(def), ty), t.Mult(t.ClassIndex(classes[def]), t.TypeIndex(ty)));
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, 1, nullptr), 0.25f);        // heavy against the default type (kinetic)
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, 3, "fire"), 0.5f);          // an unlisted class: the default class
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, 1, "plasma"), 1.0f);        // a type no class lists
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, 9, "kinetic"), 1.0f);       // an unknown def
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, -1, "kinetic"), 1.0f);
}

namespace {
// a death in a stage pulse fires a weapon with an impact pattern (the Explosion hook runs inside AddDamage)
struct ChainWorld : FakeWorld {
	const DamageParams* params = nullptr;
	bool fired = false;
	int32_t step = 0;
	void AddDamage(int32_t u, float amount, int32_t attacker, int32_t wd) override {
		FakeWorld::AddDamage(u, amount, attacker, wd);
		if (fired) return;
		fired = true;
		const float at[3] = {0, 0, 0};
		PatternImpact(*state, *defs, *params, TWO, at, NONE, step);
	}
};
} // namespace

KT1_RATE_CASE("DMG-STAGE-GROW", "a pulse an impact adds while the stages run is kept, as ipairs(pending) keeps it") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); ChainWorld w;
	const DamageParams p = Params(sps);
	w.state = &s; w.defs = &d; w.params = &p;
	w.units[1] = {};
	const float at[3] = {0, 0, 0};
	PatternImpact(s, d, p, TWO, at, NONE, 0);
	const int32_t due = s.stages.back().atStep;
	w.step = due;
	RunPatternPulses(s, d, due, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);
	KT1_CHECK_EQ(static_cast<int>(s.stages.size()), 1);                        // the second impact's stage waits
	const int32_t next = 2 * due;
	KT1_CHECK_EQ(s.stages[0].atStep, next);
}

KT1_RATE_CASE("DMG-ADOPT", "check mode: a child the Lua spawned takes 1 / n of a hit and bursts on time") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	ProjectileCreated(s, d, 200, 1, TORP);                                      // the engine's hook ran first: it looks like a parent
	AdoptChild(s, 200, TORP, 3);
	KT1_CHECK(s.parents.empty());
	KT1_CHECK_EQ(static_cast<int>(s.children.size()), 1);
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 30, TORP, 200, NONE), 0, w).damage, 10.0f);
	RunSplits(s, d, p, 3 + sps, w);
	KT1_CHECK_EQ(static_cast<int>(w.burst.size()), 1);
}
