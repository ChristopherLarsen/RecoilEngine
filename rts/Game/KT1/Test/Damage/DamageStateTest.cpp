/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/DamageState.h (step S21), engine-free: cmb_damage.lua and cmb_impact_patterns.lua as the Lua has them.
// Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageState.h"

#include <array>
#include <cmath>
#include <map>
#include <vector>

using namespace KT1::Core::Damage;
namespace Projectiles = KT1::Core::Projectiles;

namespace {

constexpr int32_t RIFLE = 0, BOMB = 1, FIRE = 2, TWO = 3, TORP = 4, PLAIN = 5, ADOT = 6, CLUSTER = 7, CLUSTER_CHILD = 8;   // weapon defs
constexpr int32_t TANK = 0, WALL = 1, ROCK = 2;                                  // unit defs: profiled, unprofiled, not damageable

struct FakeUnit { int32_t team = 0; float hp = 100, maxHp = 100; float pos[3] = {}; bool dead = false; };

struct FakeWorld : World {
	std::map<int32_t, FakeUnit> units;
	std::vector<int32_t> ally0 = {0, 1};          // teams 0 and 1 allied
	bool truce = false;
	struct Add { int32_t unit; float amount; int32_t attacker; int32_t wd; };
	std::vector<Add> adds;
	std::vector<bool> addArea;                    // each of them: part of an area hit on that unit
	std::vector<DotTick> ticks;
	struct Follow { int32_t wd; float pos[3]; float radius, amount; int32_t attacker; };
	std::vector<Follow> follows;
	int hitFx = 0;
	Projectiles::HitEnd hitEnd;                 // the last hit effect's
	std::map<int32_t, std::array<float, 3>> proPos;
	int32_t nextId = 100;
	std::vector<int32_t> spawned, deleted, burst, aimed;
	struct Spawn { int32_t wd; float pos[3]; float vel[3]; int32_t owner; int32_t team; };
	std::vector<Spawn> spawns;
	std::vector<float> randoms;   // queued Random() answers, in order (07-061)
	size_t randomNext = 0;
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
	void AddDamage(int32_t u, float amount, int32_t attacker, int32_t wd) override { adds.push_back({u, amount, attacker, wd}); addArea.push_back(AreaHit::On(u)); }
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick& t) override { ticks.push_back(t); }
	void FollowUpShield(int32_t wd, const float (&p)[3], float r, float amount, int32_t attacker) override {
		follows.push_back({wd, {p[0], p[1], p[2]}, r, amount, attacker});
	}
	void HitEffect(int32_t, const float (&)[3], Projectiles::HitEnd e) override { hitFx += 1; hitEnd = e; }
	bool ProjectilePosition(int32_t p, float (&out)[3]) override {
		auto it = proPos.find(p);
		if (it == proPos.end()) return false;
		for (int i = 0; i < 3; ++i) out[i] = it->second[i];
		return true;
	}
	void ProjectileVelocity(int32_t, float (&v)[3]) override { v[0] = 1; v[1] = -1; v[2] = 0; }
	ProjectileAim Aim(int32_t) override { ProjectileAim a; a.present = true; a.id = 7; return a; }
	int32_t SpawnChild(int32_t wd, const float (&pos)[3], const float (&vel)[3], int32_t owner, int32_t team) override {
		const int32_t id = nextId++;
		spawned.push_back(id);
		spawns.push_back({wd, {pos[0], pos[1], pos[2]}, {vel[0], vel[1], vel[2]}, owner, team});
		if (state && defs) ProjectileCreated(*state, *defs, id, owner, wd);   // the engine calls ProjectileCreated inside the spawn
		return id;
	}
	float Random() override { return randomNext < randoms.size() ? randoms[randomNext++] : 0.0f; }
	void SetAim(int32_t p, const ProjectileAim&) override { aimed.push_back(p); }
	bool SetWeave(int32_t, float, int32_t) override { return true; }
	void DeleteProjectile(int32_t p) override { deleted.push_back(p); }
	void BurstProjectile(int32_t p) override { burst.push_back(p); }
};

DamageDefs Defs() {
	DamageDefs d;
	d.weapons.resize(9);
	WeaponRules& rifle = d.weapons[RIFLE];
	rifle.rules = true; rifle.damage = 10; rifle.initial = 5;
	WeaponRules& bomb = d.weapons[BOMB];
	bomb.rules = true; bomb.damage = 40; bomb.initial = 10; bomb.aoe = 48; bomb.radius = 48; bomb.splashRadiusMu = 6;
	WeaponRules& fire = d.weapons[FIRE];
	fire.rules = true; fire.damage = 8; fire.patternDamage = 8; fire.pattern = Pattern::Incendiary; fire.patternDot = true;
	fire.dotTime = 2; fire.dotPulses = 5; fire.radius = 16;
	WeaponRules& two = d.weapons[TWO];
	two.rules = true; two.pattern = Pattern::TwoStage; two.patternDamage = 100; two.radius = 20; two.hasHitEffect = true;
	WeaponRules& torp = d.weapons[TORP];
	torp.split = true; torp.splitCount = 3; torp.selfDestructS = 1;
	WeaponRules& plain = d.weapons[PLAIN];
	plain.rules = true; plain.damage = 6; plain.dotTime = 1; plain.dotPulses = 3;
	WeaponRules& adot = d.weapons[ADOT];
	adot.rules = true; adot.damage = 10; adot.initial = 30; adot.radius = 24; adot.dotTime = 2; adot.dotPulses = 5;
	WeaponRules& cluster = d.weapons[CLUSTER];   // 07-061: scatter defaults (vy 1.04..3.12, vh 1.56..4.16) are the struct's
	cluster.clusterChildWeapon = CLUSTER_CHILD; cluster.clusterCount = 4; cluster.clusterTrigger = ClusterTrigger::Impact;
	cluster.clusterDamageShare = 0; cluster.clusterVelMode = ClusterVelMode::Scatter;
	WeaponRules& cchild = d.weapons[CLUSTER_CHILD];
	cchild.rules = true; cchild.damage = 10;
	for (WeaponRules& w: d.weapons) w.friendlyFire = false;   // the cases below set friendly fire on purpose; the D20 default is checked in DMG-PARITY-FF-DEFAULT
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
	return PatternRules(s, d, p, h, DamageRules(s, d, p, h, step, w), w);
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

KT1_CASE("DMG-CMB-006-R2", "an allied attacker's area hit is refused unless the weapon has friendly fire; a direct hit lands (D20); a self hit is governed separately") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[2] = {}; w.units[2].team = 1;
	KT1_CHECK(!(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 9, 2), 0, w).rules & RULE_FRIENDLY));   // direct: lands
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(1, TANK, 0, 50, RIFLE, 12, 2), 0, w).damage, 55.0f);
	s.inSplash = true;
	KT1_CHECK(Chain(s, d, Params(30), H(1, TANK, 0, 50, BOMB, 13, 2), 0, w).rules & RULE_FRIENDLY);       // area: refused
	s.inSplash = false;
	KT1_CHECK(!(Chain(s, d, Params(30), H(2, TANK, 1, 50, RIFLE, 10, 2), 0, w).rules & RULE_FRIENDLY));   // attacker == unit
	d.weapons[BOMB].friendlyFire = true;
	s.inSplash = true;
	KT1_CHECK(Chain(s, d, Params(30), H(1, TANK, 0, 50, BOMB, 11, 2), 0, w).damage > 0);
	s.inSplash = false;
}

KT1_CASE("DMG-PARITY-CLUMP", "D5/D24: an area hit on a mixed clump takes every unit whose volume meets the sphere, full damage, no falloff; a unit above the sphere is missed") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	for (int i = 1; i <= 5; ++i) { w.units[i] = {}; w.units[i].team = 3; w.units[i].hp = 1000; }
	w.units[1].pos[0] = 10;                            // tank near the centre
	w.units[2].pos[2] = -30;                           // inside
	w.units[3].pos[0] = 47; w.units[3].pos[1] = 5;     // edge, a little up
	w.units[4].pos[1] = 60;                            // air above the sphere: missed
	w.units[5].pos[0] = 60;                            // outside
	const float c[3] = {0, 0, 0};
	KT1_CHECK_EQ(SplashExplosion(s, d, p, BOMB, c, NONE, w), 3);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 3);
	for (const auto& a : w.adds) KT1_CHECK_EQ(a.amount, 50.0f);
}

KT1_CASE("DMG-PARITY-WALL-SPILL", "D23: the default wall spill is a fifth") {
	KT1_CHECK_EQ(DamageConfig{}.wall_spill_fraction, 0.2f);
}

KT1_CASE("DMG-PARITY-FF-DEFAULT", "D20: a weapon with no friendly_fire hits allies, as the original's DamageFriendly nil") {
	KT1_CHECK_EQ(WeaponRules{}.friendlyFire, true);
}

KT1_CASE("DMG-CMB-006-R3", "08-054: self damage is separate from friendly fire for direct, splash and delayed effects") {
	for (const bool self: {false, true}) {
		DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
		const DamageParams p = Params(30);
		w.units[1] = {}; w.units[1].hp = 1000;
		for (const int id: {PLAIN, BOMB, FIRE}) {
			d.weapons[id].friendlyFire = !self;
			d.weapons[id].selfDamage = self;
		}
		const float at[3] = {};
		KT1_CHECK(Chain(s, d, p, H(1, TANK, 0, 6, PLAIN, 9, 1), 0, w).damage == (self ? 6.0f : 0.0f));
		RunDotPulses(s, d, 30, w);
		KT1_CHECK(w.adds.size() == (self ? 2u : 0u));
		KT1_CHECK(SplashExplosion(s, d, p, BOMB, at, 1, w) == (self ? 1 : 0));
		KT1_CHECK(PatternImpact(s, d, p, FIRE, at, 1, 0));
		RunPatternPulses(s, d, 60, w);
		KT1_CHECK(w.adds.size() == (self ? 7u : 0u));
	}
}

KT1_CASE("DMG-AREA-HIT", "MO10b: cargo in the open takes an area hit, not a shot at the transport nor anything in a storage (CDamage.cpp:850-900, Unit.lua:4643-4652)") {
	KT1_CHECK(CargoTakes(false, true));
	KT1_CHECK(!CargoTakes(false, false) && !CargoTakes(true, true) && !CargoTakes(true, false));
	KT1_CHECK(!AreaHit::On(1));
	{
		const AreaHit one(1);
		KT1_CHECK(AreaHit::On(1) && !AreaHit::On(2));
		{ const AreaHit two(2); KT1_CHECK(AreaHit::On(2) && !AreaHit::On(1)); }   // a death set off another blast
		KT1_CHECK(AreaHit::On(1));
		{ const AreaHit point(1, false); KT1_CHECK(!AreaHit::On(1)); }            // or a shot of its own
		KT1_CHECK(AreaHit::On(1));
	}
	KT1_CHECK(!AreaHit::On(1));
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	w.units[1] = {}; w.units[1].hp = 1000;
	const float at[3] = {};
	KT1_CHECK_EQ(SplashExplosion(s, d, p, BOMB, at, NONE, w), 1);
	KT1_CHECK(PatternImpact(s, d, p, FIRE, at, NONE, 0));
	RunPatternPulses(s, d, 60, w);
	KT1_CHECK(w.addArea.size() > 1);
	for (const bool area : w.addArea) KT1_CHECK(area);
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

KT1_CASE("DMG-HEALTH-STAGE", "08-019/021: use the current stage for lethal damage and exclude stun") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[1].hp = 50;
	Hit h = H(1, TANK, 0, 100, TWO, 10, NONE);
	KT1_CHECK(Chain(s, d, Params(30), h, 0, w).damage == 25);
	KT1_CHECK(!s.lastKill[s.hurt.SlotOf(1)].set);
	w.units[1].hp = 26;
	h.paralyzer = true;
	KT1_CHECK(!(Chain(s, d, Params(30), h, 1, w).rules & RULE_KILL));
	h.paralyzer = false;
	KT1_CHECK(Chain(s, d, Params(30), h, 2, w).damage == 26);
	KT1_CHECK(s.lastKill[s.hurt.SlotOf(1)].amount == 25);
}

KT1_CASE("DMG-REUSED-UNIT", "08-016: a replacement unit inherits neither a kill record nor delayed health loss") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.units[1] = {}; w.units[1].hp = 5;
	w.units[2] = {}; w.units[2].hp = 5;
	for (int u: {1, 2}) Chain(s, d, Params(30), H(u, TANK, 0, 6, PLAIN, u, NONE), 0, w);
	KT1_CHECK(s.dots.size() == 4);
	s.UnitCreated(1);
	KT1_CHECK(!s.hurt.Has(1) && s.hurt.Has(2) && s.lastKill[s.hurt.SlotOf(2)].set);
	RunDotPulses(s, d, 30, w);
	KT1_CHECK(w.adds.size() == 2 && w.adds[0].unit == 2 && w.adds[1].unit == 2);
}

KT1_CASE("DMG-REUSED-SOURCE", "queued effects survive their source but cannot transfer credit to a recycled unit id") {
	DamageState s; s.Init(64);
	const DamageDefs d = Defs();
	FakeWorld w;
	w.units[0] = {};
	w.units[1] = {};
	s.dots.push_back({1, 1, PLAIN, 0, false, {}, 4});
	s.dots.push_back({2, 0, PLAIN, 1, true, {}, 3});
	s.stages.push_back({2, PLAIN, 0, {}, 8, 2});
	s.parents.push_back({7, PLAIN, 0});
	s.shots.emplace_back().hit = {0, 1};
	KT1_CHECK(!s.hurt.Has(0));
	s.UnitCreated(0);
	KT1_CHECK(s.dots.size() == 2 && s.dots[0].attacker == NONE && s.dots[1].attacker == 1);
	KT1_CHECK(s.stages[0].attacker == NONE && s.parents[0].owner == NONE);
	KT1_CHECK(s.shots[0].hit.size() == 1 && s.shots[0].hit.front() == 1);
	RunDotPulses(s, d, 1, w);
	KT1_CHECK(w.adds.size() == 1 && w.adds[0].unit == 1 && w.adds[0].attacker == NONE);
	KT1_CHECK(s.dots.size() == 1 && s.dots.front().area);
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

KT1_CASE("DMG-STAGE-HIT-END", "a second stage's look is told what the first impact struck and why the bomb ended, each bomb its own") {
	using Projectiles::EndCause;
	using Projectiles::Struck;
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10, {Struck::GroundUnit, EndCause::Struck}));
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 11, {Struck::Nothing, EndCause::Surface}));
	RunPatternPulses(s, d, 55, w);
	KT1_CHECK(w.hitFx == 1 && w.hitEnd.struck == Struck::GroundUnit && w.hitEnd.cause == EndCause::Struck);
	RunPatternPulses(s, d, 56, w);
	KT1_CHECK(w.hitFx == 2 && w.hitEnd.struck == Struck::Nothing && w.hitEnd.cause == EndCause::Surface);
}

KT1_RATE_CASE("DMG-CMB-022-R4-DEFAULTS", "the default config: 0.26 of a 100 hit at impact, the second stage 0.74 after 1.55 s") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	DamageConfig c;                                                                    // the defaults, no fixture overlay
	const DamageParams p = MakeParams(c, sps);
	KT1_CHECK_EQ(p.twoStageFirst, 0.26f);
	KT1_CHECK_EQ(p.twoStageSecond, 0.74f);
	KT1_CHECK_EQ(p.twoStageDelayS, 1.55f);
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 100, TWO, 30, NONE), 0, w).damage, 100 * p.twoStageFirst);   // 26
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10));
	KT1_CHECK_EQ(static_cast<int>(s.stages.size()), 1);
	KT1_CHECK_EQ(s.stages[0].atStep, 10 + static_cast<int32_t>(std::floor(1.55f * sps + 0.5f)));
	KT1_CHECK_EQ(s.stages[0].amount, 100 * p.twoStageSecond);                          // 74
}

KT1_RATE_CASE("DMG-CMB-022-R4-AREA", "the second stage at its due step: whoever is then in the radius, edge inside; a blast of its own, look included") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	DamageConfig c;
	const DamageParams p = MakeParams(c, sps);
	w.units[1] = {}; w.units[1].hp = 1000;                                             // stays at the centre
	w.units[2] = {}; w.units[2].hp = 1000; w.units[2].pos[0] = 20;                     // on the edge (radius 20)
	w.units[3] = {}; w.units[3].hp = 1000; w.units[3].pos[0] = 100;                    // enters before the second stage
	w.units[4] = {}; w.units[4].hp = 1000;                                             // leaves before it
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10));
	KT1_CHECK_EQ(static_cast<int>(s.stages.size()), 1);
	const int32_t due = s.stages[0].atStep;
	const float second = s.stages[0].amount;
	KT1_CHECK_EQ(due, 10 + static_cast<int32_t>(std::floor(1.55f * sps + 0.5f)));
	w.units[3].pos[0] = 5;
	w.units[4].pos[0] = 30;
	RunPatternPulses(s, d, due - 1, w);
	KT1_CHECK(w.adds.empty());
	RunPatternPulses(s, d, due, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 3);
	for (const auto& a : w.adds) KT1_CHECK(a.unit != 4 && a.amount == second);          // 74 each; unit 4 took nothing
	KT1_CHECK(s.stages.empty());
	KT1_CHECK_EQ(static_cast<int>(w.follows.size()), 1);
	KT1_CHECK(w.follows[0].wd == TWO && w.follows[0].amount == second && w.follows[0].radius == 20.0f && w.follows[0].pos[0] == 0.0f);
	KT1_CHECK_EQ(w.hitFx, 1);
	KT1_CHECK_EQ(static_cast<int>(w.ticks.size()), 1);
	KT1_CHECK(w.ticks[0].unit == NONE && w.ticks[0].radius == 20.0f && w.ticks[0].pos[0] == 0.0f);
	s.inStage = true;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, second, TWO, -1, NONE), 0, w).damage, second);   // the second stage is whole
}

KT1_CASE("DMG-CMB-022-R4-UNSET", "fractions unset (-1): the engine hit stays whole and no second stage is scheduled") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	DamageConfig c;
	c.two_stage_first_fraction = -1; c.two_stage_second_fraction = -1; c.two_stage_second_delay_s = -1;
	const DamageParams p = MakeParams(c, 30);
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 100, TWO, 30, NONE), 0, w).damage, 100.0f);
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10));
	KT1_CHECK(s.stages.empty());
	KT1_CHECK_EQ(FirstHitAmount(d, p, TWO, 100), 100.0f);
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

KT1_CASE("DMG-CMB-022-R3-SPLASH", "PRC-CO5-BURN: a splash weapon's own burn pulses land whole; its engine hit is still the Explosion's") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(30);
	d.weapons[FIRE].splashRadiusMu = 2;
	w.units[1] = {}; w.units[1].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 8, FIRE, 40, NONE), 0, w).damage, 0.0f);
	s.inStage = true;                                                           // as RunPatternPulses sets it round its AddDamage
	KT1_CHECK_EQ(Chain(s, d, p, H(1, WALL, 0, 8, FIRE, NONE, NONE), 0, w).damage, 8.0f);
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
	KT1_CHECK_EQ(t.Mult(t.ClassIndex(""), t.TypeIndex("")), 1.5f);             // the default class and type
	KT1_CHECK_EQ(t.Mult(t.ClassIndex("nobody"), t.TypeIndex("")), 1.0f);       // R1: a class the table lacks has no multipliers
	KT1_CHECK_EQ(t.TypeIndex("plasma"), NONE);
}

KT1_CASE("DMG-CMB-007-F-J", "CMB-007-F, CMB-007-J: armour: a multiplier of 0 is immunity, not an unlisted type; a type listed twice keeps the last value") {
	DamageConfig c;
	c.default_armour_class = "plain";
	c.default_damage_type = "kinetic";
	c.armour = {{"plain", {{"kinetic", 1.0f}}}, {"r", {{"quake", 0.0f}}}, {"s", {{"kinetic", 0.5f}, {"kinetic", 0.25f}}}};
	ArmourTable t; t.Build(c);
	const int32_t r = t.ClassIndex("r");
	KT1_CHECK_EQ(50.0f * t.Mult(r, t.TypeIndex("quake")), 0.0f);                       // F: immune
	KT1_CHECK_EQ(50.0f * t.Mult(r, t.TypeIndex("kinetic")), 50.0f);                    // G: the same class, an unlisted type
	KT1_CHECK_EQ(50.0f * t.Mult(t.ClassIndex("plain"), t.TypeIndex("quake")), 50.0f);  // only that class is immune
	KT1_CHECK_EQ(50.0f * t.Mult(t.ClassIndex("s"), t.TypeIndex("kinetic")), 12.5f);    // J: the last value listed
}

KT1_CASE("DMG-CMB-007-I", "armour: a class name the table lacks takes a type no class changes in full") {
	DamageConfig c;
	c.default_armour_class = "plain";
	c.default_damage_type = "kinetic";
	c.armour = {{"plain", {{"kinetic", 1.0f}}}, {"q", {{"kinetic", 0.8f}, {"burst", 0.1f}, {"surge", 2.0f}}}};
	ArmourTable t; t.Build(c);
	KT1_CHECK_EQ(50.0f * t.Mult(t.ClassIndex("T"), t.TypeIndex("surge")), 50.0f);
	KT1_CHECK_EQ(50.0f * t.Mult(t.ClassIndex("q"), t.TypeIndex("surge")), 100.0f);
}

KT1_CASE("DMG-ARMOUR-API", "CMB-007-I: an unlisted class takes every type in full; DamageApi ArmourMult: each def's class against each type is the table's own lookup") {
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
	KT1_CHECK_EQ(UnitDefArmourMult(t, d, 3, "fire"), 1.0f);          // an unlisted class: in full (R1)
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

KT1_CASE("DMG-CLUSTER-IMPACT", "07-061: a cluster parent's impact spawns count scatter children at the impact, parent owner, azimuth 2 pi k / count; a second impact spawns none; share 0 children deal nothing") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.units[1] = {};   // the firing unit
	w.randoms = {0.0f, 0.0f, 0.5f, 0.5f, 1.0f, 1.0f, 0.25f, 0.75f};   // vy then vh, per child in k order
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	KT1_CHECK_EQ(static_cast<int>(s.parents.size()), 1);
	w.proPos[50] = {10, -1, 20};   // ended the step under the surface over water: a FrameStart pass runs before its impact
	RunSplits(s, d, Params(30), 6, w);
	KT1_CHECK_EQ(static_cast<int>(s.parents.size()), 1);   // a pure cluster parent survives RunSplits
	KT1_CHECK(w.spawns.empty() && w.deleted.empty());
	KT1_CHECK_EQ(s.splits, 0);
	const float pos[3] = {10, 2, 20};
	ClusterImpact(s, d, 50, pos, false, 7, w);   // ... and it still clusters on impact
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	KT1_CHECK(s.parents.empty());
	KT1_CHECK_EQ(static_cast<int>(s.children.size()), 4);
	KT1_CHECK_EQ(static_cast<int>(w.aimed.size()), 4);   // the parent's aim, set on each child
	const float wantVy[4] = {1.04f, 2.08f, 3.12f, 1.56f};        // 1.04 + 2.08 * queued
	const float wantVh[4] = {1.56f, 2.86f, 4.16f, 3.51f};        // 1.56 + 2.60 * queued
	for (int i = 0; i < 4; ++i) {
		const FakeWorld::Spawn& sp = w.spawns[static_cast<size_t>(i)];
		KT1_CHECK_EQ(sp.wd, CLUSTER_CHILD);
		KT1_CHECK_EQ(sp.owner, 1);
		KT1_CHECK_EQ(sp.pos[0], pos[0]); KT1_CHECK_EQ(sp.pos[1], pos[1]); KT1_CHECK_EQ(sp.pos[2], pos[2]);
		KT1_CHECK(std::fabs(sp.vel[1] - wantVy[i]) < 0.001f);
		KT1_CHECK(sp.vel[1] >= 1.04f && sp.vel[1] <= 3.12f);
		const float vh = std::sqrt(sp.vel[0] * sp.vel[0] + sp.vel[2] * sp.vel[2]);
		KT1_CHECK(std::fabs(vh - wantVh[i]) < 0.001f);
		KT1_CHECK(vh >= 1.56f && vh <= 4.16f);
		// azimuths 0, 90, 180, 270 degrees: one horizontal axis, the other ~0, with these signs
		KT1_CHECK(std::fabs(sp.vel[0]) < 0.001f || std::fabs(sp.vel[2]) < 0.001f);
		if (i == 0) KT1_CHECK(sp.vel[0] > 0);
		if (i == 1) KT1_CHECK(sp.vel[2] > 0);
		if (i == 2) KT1_CHECK(sp.vel[0] < 0);
		if (i == 3) KT1_CHECK(sp.vel[2] < 0);
	}
	KT1_CHECK_EQ(static_cast<int>(w.randomNext), 8);
	ClusterImpact(s, d, 50, pos, false, 8, w);   // the latch is spent
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	w.units[2] = {}; w.units[2].hp = 1000;
	KT1_CHECK_EQ(Chain(s, d, Params(30), H(2, WALL, 0, 100, CLUSTER_CHILD, w.spawned[0], NONE), 0, w).damage, 0.0f);   // share 0: visual
}

KT1_CASE("DMG-CLUSTER-AIR", "07-061: an air hit spawns no cluster children but consumes the parent's once-only latch") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.units[1] = {};
	w.randoms = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	const float pos[3] = {10, 2, 20};
	ClusterImpact(s, d, 50, pos, true, 7, w);
	KT1_CHECK(w.spawns.empty());
	KT1_CHECK(s.parents.empty());   // consumed even on the air hit
	KT1_CHECK(s.children.empty());
	KT1_CHECK_EQ(static_cast<int>(w.randomNext), 0);
	ClusterImpact(s, d, 50, pos, false, 8, w);   // a later ground impact: still nothing
	KT1_CHECK(w.spawns.empty());
}

KT1_CASE("DMG-CLUSTER-INHERIT", "07-061: inherit children take the parent's velocity, carry share 0.26 of a hit, and never cluster themselves") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	d.weapons[CLUSTER].clusterVelMode = ClusterVelMode::Inherit;
	d.weapons[CLUSTER].clusterDamageShare = 0.26f;
	// the child weapon is cluster-capable too: its spawn makes a parent record that must be erased
	d.weapons[CLUSTER_CHILD].clusterTrigger = ClusterTrigger::Impact;
	d.weapons[CLUSTER_CHILD].clusterChildWeapon = CLUSTER_CHILD;
	d.weapons[CLUSTER_CHILD].clusterCount = 2;
	d.weapons[CLUSTER_CHILD].clusterVelMode = ClusterVelMode::Inherit;
	d.weapons[CLUSTER_CHILD].clusterDamageShare = 0.26f;
	w.state = &s; w.defs = &d;
	w.units[1] = {};
	w.randoms = {0.5f, 0.5f};
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	const float pos[3] = {10, 2, 20};
	ClusterImpact(s, d, 50, pos, false, 7, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	KT1_CHECK_EQ(static_cast<int>(w.randomNext), 0);   // inherit draws no scatter randomness
	for (const FakeWorld::Spawn& sp : w.spawns) {   // FakeWorld's parent velocity is {1, -1, 0}
		KT1_CHECK_EQ(sp.wd, CLUSTER_CHILD);
		KT1_CHECK_EQ(sp.owner, 1);
		KT1_CHECK_EQ(sp.vel[0], 1.0f); KT1_CHECK_EQ(sp.vel[1], -1.0f); KT1_CHECK_EQ(sp.vel[2], 0.0f);
	}
	KT1_CHECK(s.parents.empty());   // no child kept a parent record
	KT1_CHECK_EQ(static_cast<int>(s.children.size()), 4);
	w.units[2] = {}; w.units[2].hp = 1000;
	const float dmg = Chain(s, d, Params(30), H(2, WALL, 0, 100, CLUSTER_CHILD, w.spawned[0], NONE), 0, w).damage;
	KT1_CHECK(std::fabs(dmg - 26.0f) < 0.01f);   // 26% of the input
	ClusterImpact(s, d, w.spawned[0], pos, false, 9, w);   // the child's own impact: no grandchildren
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
}

KT1_CASE("DMG-CLUSTER-ROWS", "07-019: Rows mode gives child k its own x, y, z ranges (Random in x, y, z order) times the scale; once only; no children on an air hit") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.units[1] = {};
	WeaponRules& c = d.weapons[CLUSTER];
	c.clusterCount = 3; c.clusterVelMode = ClusterVelMode::Rows; c.clusterVelScale = 2;
	c.clusterVelRows = {0, 0, 1, 3, 1.5f, 3,   1, 2, 1, 3, 1, 2};   // two rows: child 2 takes row 0 again
	w.randoms = {0.5f, 0.5f, 0.5f,  0.0f, 1.0f, 0.0f,  1.0f, 0.0f, 1.0f};
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	const float pos[3] = {10, 2, 20};
	ClusterImpact(s, d, 50, pos, false, 7, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
	const float want[3][3] = {{0, 4, 4.5f}, {2, 6, 2}, {0, 2, 6}};
	for (int i = 0; i < 3; ++i)
		for (int a = 0; a < 3; ++a)
			KT1_CHECK(std::fabs(w.spawns[static_cast<size_t>(i)].vel[a] - want[i][a]) < 0.001f);
	ClusterImpact(s, d, 50, pos, false, 8, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
	ProjectileCreated(s, d, 51, 1, CLUSTER);
	ClusterImpact(s, d, 51, pos, true, 9, w);   // an air hit: none, latch spent
	ClusterImpact(s, d, 51, pos, false, 10, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
}

KT1_CASE("DMG-CLUSTER-MIDFLIGHT", "07-019: Time and Water triggers split the parent mid-flight in RunSplits, once, deleting it; Impact parents wait") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.units[1] = {};
	WeaponRules& c = d.weapons[CLUSTER];
	c.clusterTrigger = ClusterTrigger::Time; c.clusterTimeS = 1; c.clusterVelMode = ClusterVelMode::Inherit;
	const DamageParams p = Params(10);
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	w.proPos[50] = {0, 100, 0};
	RunSplits(s, d, p, 5, w);    // first seen at 5
	RunSplits(s, d, p, 14, w);
	KT1_CHECK(w.spawns.empty());
	RunSplits(s, d, p, 15, w);   // 1 s later
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	KT1_CHECK_EQ(static_cast<int>(w.deleted.size()), 1);
	KT1_CHECK_EQ(w.spawns[0].vel[0], 1.0f); KT1_CHECK_EQ(w.spawns[0].vel[1], -1.0f);   // inherited
	KT1_CHECK(s.parents.empty());
	RunSplits(s, d, p, 16, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	c.clusterTrigger = ClusterTrigger::Water;
	ProjectileCreated(s, d, 60, 1, CLUSTER);
	w.proPos[60] = {0, 5, 0};
	RunSplits(s, d, p, 20, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 4);
	w.proPos[60] = {0, -1, 0};
	RunSplits(s, d, p, 21, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 8);
	KT1_CHECK_EQ(static_cast<int>(w.deleted.size()), 2);
}

KT1_CASE("DMG-DS222-SHOT-DOWN-SPLIT", "DS-000222: a missile shot down splits once into its children, with its velocity and owner; they never split; an impact splits nothing") {
	DamageState s; s.Init(64); DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.units[1] = {};
	WeaponRules& c = d.weapons[CLUSTER];
	c.clusterTrigger = ClusterTrigger::Killed; c.clusterCount = 3; c.clusterVelMode = ClusterVelMode::Inherit; c.clusterDamageShare = -1;
	d.weapons[CLUSTER_CHILD].clusterTrigger = ClusterTrigger::Killed;   // even a child that could split does not
	d.weapons[CLUSTER_CHILD].clusterChildWeapon = CLUSTER_CHILD;
	d.weapons[CLUSTER_CHILD].clusterCount = 3;
	const float at[3] = {5, 90, 7};
	ProjectileCreated(s, d, 50, 1, CLUSTER);
	KT1_CHECK(ClusterKilled(s, d, 50, at, 9, w));
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
	KT1_CHECK_EQ(w.spawns[2].vel[0], 1.0f); KT1_CHECK_EQ(w.spawns[2].vel[1], -1.0f);
	KT1_CHECK(!ClusterKilled(s, d, 50, at, 10, w));
	for (const int32_t child : std::vector<int32_t>(w.spawned)) KT1_CHECK(!ClusterKilled(s, d, child, at, 10, w));
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
	ProjectileCreated(s, d, 51, 1, CLUSTER);
	ClusterImpact(s, d, 51, at, false, 11, w);
	KT1_CHECK(!ClusterKilled(s, d, 51, at, 11, w));
	KT1_CHECK_EQ(static_cast<int>(w.spawns.size()), 3);
}

KT1_RATE_CASE("DMG-DS36-PATTERN-3D", "DS-000036: a two-stage second stage and incendiary pulses miss an aircraft overhead, as FAF's 3D DamageArea") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	DamageConfig c;
	const DamageParams p = MakeParams(c, sps);
	w.units[1] = {}; w.units[1].hp = 1000;                                             // at the impact
	w.units[2] = {}; w.units[2].hp = 1000; w.units[2].pos[0] = 5; w.units[2].pos[1] = 144;   // over it, high above
	const float at[3] = {0, 0, 0};
	KT1_CHECK(PatternImpact(s, d, p, TWO, at, NONE, 10));
	RunPatternPulses(s, d, s.stages[0].atStep, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);
	KT1_CHECK(w.adds[0].unit == 1);
	w.adds.clear();
	KT1_CHECK(PatternImpact(s, d, p, FIRE, at, NONE, 10));
	const size_t pulses = s.stages.size();
	KT1_CHECK(pulses > 0);
	for (int32_t st = 10; !s.stages.empty() && st < 10 + 60 * sps; ++st) RunPatternPulses(s, d, st, w);
	KT1_CHECK_EQ(w.adds.size(), pulses);
	for (const auto& a : w.adds) KT1_CHECK(a.unit == 1);
}

KT1_RATE_CASE("DMG-SPLASH-AIR", "a burst at a flying unit's height: the area hit and its pulses damage the flying unit within the radius, as the original's flak (DetonatesAtTargetHeight, DamageArea hits air)") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	const DamageParams p = Params(sps);
	const float burst[3] = {0, 80, 0};                                          // in the air, at the target's height
	w.units[1] = {}; w.units[1].hp = 1000; w.units[1].pos[0] = 20; w.units[1].pos[1] = 80;   // the aircraft, inside the radius
	w.units[2] = {}; w.units[2].hp = 1000; w.units[2].pos[0] = 50; w.units[2].pos[1] = 80;   // a wingman beyond the radius
	KT1_CHECK_EQ(SplashExplosion(s, d, p, BOMB, burst, NONE, w), 1);            // a splash unit's own area hit (6 map units = 48)
	KT1_CHECK_EQ(w.adds[0].unit, 1);
	w.adds.clear();
	w.units[2].pos[0] = 30;                                                     // beyond the smaller radius of the pulses (24)
	ExplosionAt(s, d, ADOT, 9, burst);
	KT1_CHECK_EQ(Chain(s, d, p, H(1, TANK, 0, 10, ADOT, 9, NONE), 0, w).damage, 40.0f);   // the engine's first hit on the aircraft
	RunDotPulses(s, d, s.dots[0].atStep, w);
	KT1_CHECK_EQ(static_cast<int>(w.adds.size()), 1);                          // the pulse, centred on the burst, reaches the aircraft
	KT1_CHECK_EQ(w.adds[0].unit, 1);
}

// Original: CMB-007 v3 R1 (source read SRC-CMB7-01): a unit whose data names no class takes the fallback class.
KT1_CASE("CMB-007-H", "data names no class: the fallback class, so 50 kinetic stays 50") {
	DamageConfig c;
	c.default_armour_class = "plain";
	c.default_damage_type = "kinetic";
	c.armour = {{"plain", {{"kinetic", 1.0f}}}, {"q", {{"kinetic", 0.8f}}}};
	ArmourTable t; t.Build(c);
	KT1_CHECK_EQ(t.ClassIndex(""), t.ClassIndex("plain"));
	KT1_CHECK_EQ(50.0f * t.Mult(t.ClassIndex(""), t.TypeIndex("kinetic")), 50.0f);
}
