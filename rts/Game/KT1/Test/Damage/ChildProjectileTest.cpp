/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/DamageState.h child projectiles (07-019), engine-free: a burst_fragments parent spawns its children
// once on impact (never against an air unit), a burst child may itself burst, and a zigzag child decays its weave.
// Fixture values are invented (DESIGN), not the pack's. The torpedo weave and divisor are DamageStateTest's
// (DMG-CMB-022-R5, DMG-ADOPT) and are only re-checked here where the two paths meet.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/DamageState.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

using namespace KT1::Core::Damage;

namespace {

constexpr int32_t A = 0, B = 1, C = 2, TORP = 3;   // weapon defs: burst parent, burst/zigzag child, leaf grandchild, torpedo

struct FakeWorld : World {
	struct Spawn { int32_t id = NONE, wd = NONE; float pos[3] = {}; float vel[3] = {}; int32_t owner = NONE, team = NONE; };
	struct Weave { int32_t projectile = NONE; float amplitude = 0; int32_t every = 0; };
	std::map<int32_t, int32_t> teams;               // unit -> team
	DamageState* state = nullptr;
	const DamageDefs* defs = nullptr;
	int32_t nextId = 100;
	std::vector<Spawn> spawned;
	std::vector<Weave> weaves;

	bool ValidUnit(int32_t u) override { return teams.count(u) != 0; }
	bool DeadUnit(int32_t) override { return false; }
	int32_t UnitTeam(int32_t u) override { const auto it = teams.find(u); return it == teams.end() ? NONE : it->second; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Truce(int32_t, int32_t) override { return false; }
	bool Health(int32_t, float&, float&) override { return false; }
	bool Position(int32_t, float (&)[3]) override { return false; }
	void UnitsInSphere(const float (&)[3], float, std::vector<int32_t>&) override {}
	void UnitsInCylinder(float, float, float, std::vector<int32_t>&) override {}
	void AddDamage(int32_t, float, int32_t, int32_t) override {}
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick&) override {}
	void HitEffect(int32_t, const float (&)[3]) override {}
	bool ProjectilePosition(int32_t, float (&p)[3]) override { p[0] = 0; p[1] = 5; p[2] = 0; return true; }
	void ProjectileVelocity(int32_t, float (&v)[3]) override { v[0] = 1; v[1] = -1; v[2] = 0; }
	ProjectileAim Aim(int32_t) override { return {}; }
	int32_t SpawnChild(int32_t wd, const float (&pos)[3], const float (&vel)[3], int32_t owner, int32_t team) override {
		Spawn s;
		s.id = nextId++; s.wd = wd; s.owner = owner; s.team = team;
		for (int i = 0; i < 3; ++i) { s.pos[i] = pos[i]; s.vel[i] = vel[i]; }
		spawned.push_back(s);
		if (state != nullptr && defs != nullptr) ProjectileCreated(*state, *defs, s.id, owner, wd);   // the engine calls it inside the spawn
		return s.id;
	}
	void SetAim(int32_t, const ProjectileAim&) override {}
	bool SetWeave(int32_t projectile, float amplitude, int32_t every) override {
		weaves.push_back({projectile, amplitude, every});
		return true;
	}
	void DeleteProjectile(int32_t) override {}
	void BurstProjectile(int32_t) override {}
};

DamageDefs BurstDefs() {
	DamageDefs d;
	d.weapons.resize(4);
	WeaponRules& a = d.weapons[A];
	a.pattern = Pattern::BurstFragments; a.childCount = 3; a.childWeaponDef = B;
	WeaponRules& b = d.weapons[B];
	b.pattern = Pattern::BurstFragments; b.childCount = 2; b.childWeaponDef = C;
	WeaponRules& t = d.weapons[TORP];
	t.split = true; t.splitCount = 3;
	d.units.resize(1);
	return d;
}

DamageDefs ZigzagDefs() {
	DamageDefs d;
	d.weapons.resize(4);
	WeaponRules& a = d.weapons[A];
	a.pattern = Pattern::BurstFragments; a.childCount = 3; a.childWeaponDef = B;
	d.weapons[B].childZigzag = true;                                   // a leaf child: zigzag is its own, not a burst's
	WeaponRules& t = d.weapons[TORP];
	t.split = true; t.splitCount = 3; t.childWeaveMu = 2; t.childWeaveFrequency = 0.5f;
	d.units.resize(1);
	return d;
}

DamageParams Params(int sps) { return MakeParams(DamageConfig{}, sps); }

bool HasParent(const DamageState& s, int32_t projectile) {
	for (const SplitParent& p : s.parents) if (p.projectile == projectile) return true;
	return false;
}

const SplitChild* ChildOf(const DamageState& s, int32_t projectile) {
	for (const SplitChild& c : s.children) if (c.projectile == projectile) return &c;
	return nullptr;
}

const FakeWorld::Weave* WeaveOf(const FakeWorld& w, int32_t projectile) {
	for (const FakeWorld::Weave& v : w.weaves) if (v.projectile == projectile) return &v;
	return nullptr;
}

int32_t EveryFor(int sps, float frequency, const DamageParams& p) {
	return std::max<int32_t>(1, static_cast<int32_t>(std::floor(static_cast<float>(sps) / std::max(frequency, p.weaveMinFrequency) + 0.5f)));
}

HitResult Chain(DamageState& s, const DamageDefs& d, const DamageParams& p, int32_t wd, int32_t projectile, float damage, World& w) {
	Hit h;
	h.unit = 1; h.unitDef = 0; h.unitTeam = 0; h.damage = damage; h.weaponDef = wd; h.projectile = projectile;
	return PatternRules(s, d, p, h, DamageRules(s, d, p, h, 0, w));
}

} // namespace

KT1_CASE("DMG-CHILD-BURST", "a burst parent spawns its children once at the impact point; a burst child bursts again") {
	DamageState s; s.Init(64); const DamageDefs d = BurstDefs(); FakeWorld w;
	w.state = &s; w.defs = &d; w.teams[7] = 2;
	ProjectileCreated(s, d, 50, 7, A);
	KT1_CHECK(HasParent(s, 50));
	const float at[3] = {10, 20, 30};
	KT1_CHECK_EQ(ChildImpact(s, d, 50, A, at, 7, false, 100, w), 3);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 3);
	for (const FakeWorld::Spawn& sp : w.spawned) {
		KT1_CHECK_EQ(sp.wd, B);
		KT1_CHECK_EQ(sp.owner, 7);
		KT1_CHECK_EQ(sp.team, 2);
		for (int i = 0; i < 3; ++i) KT1_CHECK_EQ(sp.pos[i], at[i]);
		const SplitChild* c = ChildOf(s, sp.id);
		KT1_CHECK(c != nullptr && c->weaponDef == B && c->bornStep == 100);
	}
	KT1_CHECK(!HasParent(s, 50));
	KT1_CHECK_EQ(ChildImpact(s, d, 50, A, at, 7, false, 101, w), 0);          // once only
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 3);
	const int32_t firstB = w.spawned[0].id;
	KT1_CHECK(HasParent(s, firstB));                                           // a burst child is a parent itself
	const float at2[3] = {-5, 0, 7};
	KT1_CHECK_EQ(ChildImpact(s, d, firstB, B, at2, 7, false, 102, w), 2);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 5);
	KT1_CHECK_EQ(w.spawned[3].wd, C);
	KT1_CHECK_EQ(w.spawned[4].wd, C);
	for (int i = 0; i < 3; ++i) KT1_CHECK_EQ(w.spawned[3].pos[i], at2[i]);
	KT1_CHECK(!HasParent(s, firstB));
	KT1_CHECK(HasParent(s, w.spawned[1].id));
	const SplitChild* g = ChildOf(s, w.spawned[3].id);
	KT1_CHECK(g != nullptr && g->weaponDef == C && g->bornStep == 102);
}

KT1_CASE("DMG-CHILD-AIR", "an air hit consumes a burst parent and spawns nothing; a burst child takes its whole hit, a torpedo child a share") {
	DamageState s; s.Init(64); const DamageDefs d = BurstDefs(); FakeWorld w;
	w.state = &s; w.defs = &d; w.teams[7] = 2;
	const float at[3] = {10, 20, 30};
	ProjectileCreated(s, d, 60, 7, A);
	KT1_CHECK_EQ(ChildImpact(s, d, 60, A, at, 7, true, 100, w), 0);
	KT1_CHECK(w.spawned.empty());
	KT1_CHECK(!HasParent(s, 60));                                              // consumed, air included
	KT1_CHECK(s.children.empty());
	KT1_CHECK_EQ(ChildImpact(s, d, 60, A, at, 7, false, 101, w), 0);          // and gone for good
	ProjectileCreated(s, d, 61, 7, A);
	KT1_CHECK_EQ(ChildImpact(s, d, 61, A, at, 7, false, 102, w), 3);
	const DamageParams p = Params(30);
	KT1_CHECK_EQ(Chain(s, d, p, B, w.spawned[0].id, 30, w).damage, 30.0f);    // no divisor for a burst child
	ProjectileCreated(s, d, 62, 7, TORP);
	AdoptChild(s, 62, TORP, 0);
	KT1_CHECK_EQ(Chain(s, d, p, TORP, 62, 30, w).damage, 30.0f / 3.0f);       // a torpedo child still takes 1 / split_count
}

KT1_RATE_CASE("DMG-CHILD-ZIGZAG", "a zigzag child weaves at 10.4 map units in the hold, decays at 0.104k a second, then settles at 0.52") {
	const int sps = testCase.StepsPerSecond();
	DamageState s; s.Init(64); const DamageDefs d = ZigzagDefs(); FakeWorld w;
	w.state = &s; w.defs = &d; w.teams[7] = 2;
	const DamageParams p = Params(sps);
	const float elmos = p.elmosPerMu;
	ProjectileCreated(s, d, 50, 7, A);
	const float at[3] = {0, 0, 0};
	KT1_CHECK_EQ(ChildImpact(s, d, 50, A, at, 7, false, 100, w), 3);
	const int32_t zig = w.spawned[0].id;
	ProjectileCreated(s, d, 60, 7, TORP);
	AdoptChild(s, 60, TORP, 100);

	auto weaveAt = [&](int32_t step) {
		w.weaves.clear();
		RunSplits(s, d, p, step, w);
		return WeaveOf(w, zig);
	};

	const FakeWorld::Weave* hold = weaveAt(100);
	KT1_CHECK(hold != nullptr);
	if (hold != nullptr) {
		KT1_CHECK_EQ(hold->amplitude, 10.4f * elmos);
		KT1_CHECK_EQ(hold->every, EveryFor(sps, 1.04f, p));
	}
	const FakeWorld::Weave* torp = WeaveOf(w, 60);                             // the torpedo weave is untouched
	KT1_CHECK(torp != nullptr);
	if (torp != nullptr) {
		KT1_CHECK_EQ(torp->amplitude, 2.0f * elmos);
		KT1_CHECK_EQ(torp->every, EveryFor(sps, 0.5f, p));
	}
	const FakeWorld::Weave* still = weaveAt(109);                              // age 9 steps: still the hold
	KT1_CHECK(still != nullptr);
	if (still != nullptr) KT1_CHECK_EQ(still->amplitude, 10.4f * elmos);
	const FakeWorld::Weave* k9 = weaveAt(110);                                 // age 10 steps: k = 9
	KT1_CHECK(k9 != nullptr);
	if (k9 != nullptr) {
		KT1_CHECK_EQ(k9->amplitude, 1.04f * 9.0f * elmos);
		KT1_CHECK_EQ(k9->every, EveryFor(sps, 0.104f * 9.0f, p));
	}
	const FakeWorld::Weave* k1 = weaveAt(135);                                 // age 35 steps: k = 1
	KT1_CHECK(k1 != nullptr);
	if (k1 != nullptr) {
		KT1_CHECK_EQ(k1->amplitude, 1.04f * elmos);
		KT1_CHECK_EQ(k1->every, EveryFor(sps, 0.104f, p));
	}
	const FakeWorld::Weave* settled = weaveAt(200);
	KT1_CHECK(settled != nullptr);
	if (settled != nullptr) {
		KT1_CHECK_EQ(settled->amplitude, 0.52f * elmos);
		KT1_CHECK_EQ(settled->every, EveryFor(sps, 1.04f, p));
	}
}
