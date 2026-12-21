/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/DamageSave.h (LUA-FREE H06 part 2), engine-free: a damage and blast state saved mid-game and loaded into
// fresh ones writes the same bytes and runs on bit for bit as the unbroken one; a cut, padded or other-sized chunk is
// refused. Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/DamageSave.h"

#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

using namespace KT1::Core::Damage;
namespace Projectiles = KT1::Core::Projectiles;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t MAX_UNITS = 64;
constexpr int32_t RIFLE = 0, BOMB = 1, FIRE = 2, TWO = 3, TORP = 4, PLAIN = 5, AREA = 6, WEAPONS = 7;   // weapon defs
constexpr int32_t TANK = 1, PLANE = 3, GIANTAIR = 4, WALLS = 5, UNIT_DEFS = 6;                        // unit defs
constexpr int32_t BLAST_WD = 6;

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float vel[3] = {};
	bool dead = false;
	AirState air = AirState::NotAircraft;
};

// every call that reaches the engine, in order, as numbers: two runs that call alike leave equal traces
struct FakeWorld : BlastWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, std::array<float, 3>> proPos;
	float ground = 0;
	int32_t nextId = 100;
	DamageState* state = nullptr;
	const DamageDefs* defs = nullptr;
	std::vector<float> trace;

	void T(std::initializer_list<float> v) { trace.insert(trace.end(), v); }
	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Truce(int32_t, int32_t) override { return false; }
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
	void AddDamage(int32_t u, float amount, int32_t attacker, int32_t wd) override {
		T({1, static_cast<float>(u), amount, static_cast<float>(attacker), static_cast<float>(wd)});
		if (units.count(u)) units[u].hp -= amount;
	}
	void ClearBlocking(int32_t u) override { T({2, static_cast<float>(u)}); }
	void Show(const DotTick& t) override { T({3, static_cast<float>(t.unit), t.pos[0], t.pos[2], t.radius}); }
	void HitEffect(int32_t wd, const float (&p)[3], Projectiles::HitEnd e) override {
		T({4, static_cast<float>(wd), p[0], p[2], static_cast<float>(e.struck), static_cast<float>(e.cause)});
	}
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
		T({5, static_cast<float>(id)});
		proPos[id] = {0, -2, 0};
		if (state && defs) ProjectileCreated(*state, *defs, id, owner, wd);   // the engine calls ProjectileCreated inside the spawn
		return id;
	}
	void SetAim(int32_t p, const ProjectileAim&) override { T({6, static_cast<float>(p)}); }
	bool SetWeave(int32_t p, float a, int32_t every) override { T({7, static_cast<float>(p), a, static_cast<float>(every)}); return true; }
	void DeleteProjectile(int32_t p) override { T({8, static_cast<float>(p)}); proPos.erase(p); }
	void BurstProjectile(int32_t p) override { T({9, static_cast<float>(p)}); proPos.erase(p); }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool BeingBuilt(int32_t) override { return false; }
	float BuildProgress(int32_t) override { return 1.0f; }
	bool Transported(int32_t) override { return false; }
	AirState Air(int32_t u) override { return units.count(u) ? units[u].air : AirState::NotAircraft; }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float GroundHeight(float, float) override { return ground; }
	bool StartCrash(int32_t u) override { if (units.count(u)) units[u].air = AirState::Crashing; T({10, static_cast<float>(u)}); return true; }
	void SetNeutral(int32_t u) override { T({11, static_cast<float>(u)}); }
	void StopOrder(int32_t) override {}
	void SensorsOff(int32_t) override {}
	void ShieldOff(int32_t) override {}
	void Destroy(int32_t u) override { T({12, static_cast<float>(u)}); if (units.count(u)) units[u].dead = true; }
	bool CargoNoBlast(int32_t, int32_t) override { return false; }
	void CargoFall(int32_t u, int32_t, int32_t, int32_t) override { T({13, static_cast<float>(u)}); }
	int32_t ShieldBlast(const float (&)[3], float, float, int32_t, int32_t) override { return NONE; }
	float Shelter(int32_t, int32_t, float amount) override { return amount; }
	void CreditKill(int32_t, int32_t, int32_t attacker, float mass) override { T({14, static_cast<float>(attacker), mass}); }
	void CrashTrail(int32_t) override {}
	void CrashBurst(const float (&)[3]) override {}
	void Scorch(const float (&)[3]) override {}
	void LogBlast(const BlastRecord& r) override { T({15, static_cast<float>(r.unit)}); }
};

struct Game {
	DamageConfig config;
	ArmourTable armour;
	DamageDefs defs;
	DamageParams params;
	BlastDefs blasts;
	BlastParams blastParams;
	BlastContext Cx() const { return {defs, blasts, armour, blastParams}; }

	Game() {
		config.elmos_per_mu = 8;
		config.death_threshold = 2;
		config.giant_tier = 4;
		config.two_stage_first_fraction = 0.25f; config.two_stage_second_fraction = 0.75f; config.two_stage_second_delay_s = 1.5f;
		config.death_blast_beat_s = 0.2f;
		config.land_death_to_wreck_s = 0.3f;
		config.structure_blasts = {{"T4-WALLS-X", 100, 2, 50, 4, ""}};
		config.blasts = {{"T4-AIR-GIANT-X", 300, 3, ""}};
		armour.Build(config);
		params = MakeParams(config, 30);
		blastParams = MakeBlastParams(config, 30, BLAST_WD);
		defs.weapons.resize(WEAPONS);
		WeaponRules& rifle = defs.weapons[RIFLE];
		rifle.rules = true; rifle.damage = 10; rifle.initial = 5;
		WeaponRules& bomb = defs.weapons[BOMB];
		bomb.rules = true; bomb.damage = 40; bomb.initial = 10; bomb.aoe = 48; bomb.radius = 48; bomb.splashRadiusMu = 6;
		WeaponRules& fire = defs.weapons[FIRE];
		fire.rules = true; fire.damage = 8; fire.patternDamage = 8; fire.pattern = Pattern::Incendiary; fire.patternDot = true;
		fire.dotTime = 2; fire.dotPulses = 5; fire.radius = 16;
		WeaponRules& two = defs.weapons[TWO];
		two.pattern = Pattern::TwoStage; two.patternDamage = 100; two.radius = 20; two.hasHitEffect = true;
		WeaponRules& torp = defs.weapons[TORP];
		torp.split = true; torp.splitCount = 3; torp.selfDestructS = 1; torp.childWeaveMu = 2; torp.childWeaveFrequency = 3;
		WeaponRules& plain = defs.weapons[PLAIN];
		plain.rules = true; plain.damage = 6; plain.dotTime = 1; plain.dotPulses = 3;
		WeaponRules& area = defs.weapons[AREA];
		area.rules = true; area.damage = 5; area.initial = 3; area.radius = 10; area.dotTime = 1; area.dotPulses = 4;
		defs.units.resize(UNIT_DEFS);
		for (UnitRules& u : defs.units) { u.profiled = true; u.armourClass = armour.ClassIndex("none"); }
		blasts.units.resize(UNIT_DEFS);
		BlastDefSource tank; tank.deathBlast = "40, 1.5"; tank.mobile = true; tank.mass = 100;
		blasts.units[TANK] = MakeBlastDef(tank, config, armour);
		BlastDefSource plane; plane.canFly = true; plane.mass = 50; plane.deathBlast = "10,1";
		blasts.units[PLANE] = MakeBlastDef(plane, config, armour);
		BlastDefSource giant; giant.code = "T4-AIR-GIANT-X"; giant.tier = 4; giant.aircraft = true; giant.mobile = true; giant.mass = 9000;
		blasts.units[GIANTAIR] = MakeBlastDef(giant, config, armour);
		BlastDefSource walls; walls.code = "T4-WALLS-X"; walls.tier = 4;
		blasts.units[WALLS] = MakeBlastDef(walls, config, armour);
	}
};

struct Run {
	DamageState damage;
	BlastState blast;
	AdapterSave adapter;
	FakeWorld world;
	void Init(int32_t maxUnits) { damage.Init(maxUnits); blast.Init(maxUnits); }
	void Bind(const Game& g) { world.state = &damage; world.defs = &g.defs; }
};

Hit H(int32_t unit, int32_t team, float dmg, int32_t wd, int32_t pro, int32_t attacker) {
	Hit h;
	h.unit = unit; h.unitDef = TANK; h.unitTeam = team; h.damage = dmg; h.weaponDef = wd; h.projectile = pro; h.attacker = attacker;
	return h;
}

void Chain(Run& r, const Game& g, const Hit& h, int32_t step) {
	PatternRules(r.damage, g.defs, g.params, h, DamageRules(r.damage, g.defs, g.params, h, step, r.world), r.world);
}

FakeUnit U(int32_t def, int32_t team, float x, float y = 0, float z = 0) {
	FakeUnit u; u.def = def; u.team = team; u.pos[0] = x; u.pos[1] = y; u.pos[2] = z;
	return u;
}

// a game two steps in: every list and record of both states holds something
void Busy(Run& r, const Game& g) {
	r.Init(MAX_UNITS);
	r.Bind(g);
	FakeWorld& w = r.world;
	w.units[1] = U(TANK, 0, 0);
	w.units[2] = U(TANK, 1, 5);
	w.units[3] = U(TANK, 1, 8, 0, 3);
	w.units[4] = U(PLANE, 1, 30, 50); w.units[4].air = AirState::Flying; w.units[4].hp = 0;
	w.units[5] = U(GIANTAIR, 1, 60, 100); w.units[5].air = AirState::Flying; w.units[5].vel[0] = 2;
	w.units[6] = U(TANK, 1, 200);
	w.units[8] = U(WALLS, 1, 300);
	w.units[9] = U(TANK, 0, 100);
	w.units[10] = U(TANK, 1, 305);
	Chain(r, g, H(2, 1, 20, RIFLE, 10, 9), 0);               // a point shot's first hit
	Chain(r, g, H(3, 1, 30, AREA, 11, 9), 0);                // an area shot: initial once, pulses once
	Chain(r, g, H(2, 1, 20, AREA, 11, 9), 0);
	Chain(r, g, H(2, 1, 20, PLAIN, 12, 9), 0);               // a point shot's pulses
	w.units[3].hp = 10;
	Chain(r, g, H(3, 1, 20, RIFLE, 13, 9), 1);               // a kill
	const float at[3] = {5, 0, 0};
	PatternImpact(r.damage, g.defs, g.params, FIRE, at, 9, 0);
	PatternImpact(r.damage, g.defs, g.params, TWO, at, 9, 1, {Projectiles::Struck::Feature, Projectiles::EndCause::Struck});
	ProjectileCreated(r.damage, g.defs, 50, 9, TORP);
	ProjectileCreated(r.damage, g.defs, 51, 9, TORP);
	w.proPos[50] = {0, -1, 0};                               // under water: it splits
	w.proPos[51] = {0, 5, 0};                                // above: it stays a parent
	RunSplits(r.damage, g.defs, g.params, 1, w);
	r.damage.children[0].share = 0.26f;   // a cluster child's share (07-061): not the -1 sentinel, so the roundtrip must carry it
	BlastUnitDamaged(r.blast, g.Cx(), {4, PLANE, 1, 9, 0, false}, 1, w);   // its fall starts
	MarkNoBlast(r.blast, 7);
	BlastUnitDestroyed(r.blast, g.Cx(), {6, TANK, 1, NONE, false, false}, 2, w);       // a beat later
	BlastUnitDestroyed(r.blast, g.Cx(), {5, GIANTAIR, 1, NONE, false, false}, 2, w);   // its landing worked out
	r.blast.keepLog = true;
	BlastUnitDestroyed(r.blast, g.Cx(), {8, WALLS, 1, NONE, false, false}, 2, w);      // now, logged
	r.adapter.driven = true;
	r.adapter.luaLog = true;
	r.adapter.hooked = true;
	for (int i = 0; i < HOOK_COUNT; ++i) r.adapter.hooks[i] = i % 3 == 0 ? -2 : 3 + i;
	r.adapter.deadDef = {{5, GIANTAIR}, {6, TANK}, {8, WALLS}};
	r.adapter.asked = 0;
}

std::string Saved(const Run& r) {
	Writer w;
	SaveAll(r.damage, r.blast, r.adapter, w);
	return w.Bytes();
}

SaveLimits Limits() { return {MAX_UNITS, WEAPONS, UNIT_DEFS}; }

bool LoadInto(Run& r, const std::string& bytes, int32_t maxUnits = MAX_UNITS) {
	r.Init(maxUnits);
	Reader in(bytes);
	return LoadAll(r.damage, r.blast, r.adapter, in, Limits());
}

// one step of the rule's passes, in the frame's order, with a new hit now and then
void Step(Run& r, const Game& g, int32_t s) {
	if (s == 10) Chain(r, g, H(1, 0, 15, AREA, 20, 2), s);
	if (s == 40) { r.world.units[4].pos[1] = 0; r.world.ground = -5; }   // the plane meets water
	RunDotPulses(r.damage, g.defs, s, r.world);
	RunSplits(r.damage, g.defs, g.params, s, r.world);
	RunPatternPulses(r.damage, g.defs, s, r.world);
	RunBlasts(r.blast, g.Cx(), s, r.world);
}

} // namespace

KT1_CASE("DMG-SAVE-ROUNDTRIP", "a loaded damage state writes the same bytes and runs on bit for bit as the unbroken one") {
	const Game g;
	Run a;
	Busy(a, g);
	KT1_CHECK(a.damage.hurt.Size() >= 2 && !a.damage.shots.empty() && !a.damage.dots.empty() && !a.damage.stages.empty());
	KT1_CHECK(!a.damage.parents.empty() && !a.damage.children.empty() && a.damage.splits == 1);
	KT1_CHECK(!a.blast.falling.Empty() && !a.blast.beats.empty() && !a.blast.falls.empty() && !a.blast.log.empty());
	KT1_CHECK(!a.blast.lastBlast.hits.empty());
	const std::string bytes = Saved(a);

	Run b;
	KT1_CHECK(LoadInto(b, bytes));
	KT1_CHECK(Saved(b) == bytes);
	KT1_CHECK_EQ(static_cast<int>(b.damage.children.size()), 3);
	KT1_CHECK_EQ(b.damage.children[0].share, 0.26f);   // the cluster child's share survived the save, bit for bit
	KT1_CHECK(b.adapter.driven && b.adapter.luaLog && b.adapter.hooked && b.adapter.hooks[1] == 4 && b.adapter.deadDef.size() == 3);

	const PatternPulse& second = b.damage.stages.back();
	KT1_CHECK(second.weaponDef == TWO && second.end.struck == Projectiles::Struck::Feature && second.end.cause == Projectiles::EndCause::Struck);

	{   // the loaded child's share scales its hit (07-061); checked on a copy before the steps, which end the child by its self-destruct age
		DamageState copy = b.damage;
		HitResult in; in.damage = 100;
		const HitResult scaled = PatternRules(copy, g.defs, g.params, H(2, 1, 100, TORP, copy.children[0].projectile, NONE), in, b.world);
		KT1_CHECK(std::fabs(scaled.damage - 26.0f) < 0.01f);
	}

	b.world = a.world;   // the engine's side of a load: the same units and projectiles
	b.Bind(g);
	a.world.trace.clear();
	b.world.trace.clear();
	for (int32_t s = 3; s < 120; ++s) { Step(a, g, s); Step(b, g, s); }
	KT1_CHECK(!a.world.trace.empty());
	KT1_CHECK(a.world.trace.size() == b.world.trace.size());
	KT1_CHECK(std::memcmp(a.world.trace.data(), b.world.trace.data(), a.world.trace.size() * sizeof(float)) == 0);
	KT1_CHECK(a.blast.falling.Empty() && a.blast.beats.empty() && a.blast.falls.empty());   // everything came due
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("DMG-SAVE-REFUSE", "a chunk cut short, with bytes past its end, of another unit limit, or into a used state, is refused") {
	const Game g;
	Run a;
	Busy(a, g);
	const std::string bytes = Saved(a);
	int accepted = 0;
	for (size_t n = 0; n < bytes.size(); ++n) {
		Run c;
		if (LoadInto(c, bytes.substr(0, n))) accepted += 1;
	}
	KT1_CHECK_EQ(accepted, 0);
	Run padded;
	KT1_CHECK(!LoadInto(padded, bytes + std::string(1, '\0')));
	Run fewer;
	KT1_CHECK(!LoadInto(fewer, bytes, MAX_UNITS / 2));
	Run used;
	Busy(used, g);
	Reader in(bytes);
	KT1_CHECK(!LoadAll(used.damage, used.blast, used.adapter, in, Limits()));
	SaveLimits fewDefs = Limits();
	fewDefs.weaponDefs = TORP;                               // the torpedo's def is out of range
	Run c;
	c.Init(MAX_UNITS);
	Reader in2(bytes);
	KT1_CHECK(!LoadAll(c.damage, c.blast, c.adapter, in2, fewDefs));
}

KT1_CASE("DMG-SAVE-STAGE-END", "a later stage's hit end outside its kinds is refused") {
	const Game g;
	Run a;
	Busy(a, g);
	const PatternPulse good = a.damage.stages.back();
	a.damage.stages.back().end.struck = static_cast<Projectiles::Struck>(6);
	Run b;
	KT1_CHECK(!LoadInto(b, Saved(a)));
	a.damage.stages.back() = good;
	a.damage.stages.back().end.cause = static_cast<Projectiles::EndCause>(6);
	Run c;
	KT1_CHECK(!LoadInto(c, Saved(a)));
	a.damage.stages.back() = good;
	Run d;
	KT1_CHECK(LoadInto(d, Saved(a)));
}
