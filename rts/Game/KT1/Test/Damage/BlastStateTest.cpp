/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/BlastState.h (step S21), engine-free: death_blast.lua and spc_death.lua ForDef as the Lua has them.
// Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/BlastState.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

using namespace KT1::Core::Damage;

namespace {

constexpr int32_t TANK = 1, BIG = 2, PLANE = 3, GIANTAIR = 4, WALLS = 5;   // unit defs

struct FakeUnit {
	int32_t def = TANK, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float vel[3] = {};
	bool dead = false, built = true, transported = false;
	AirState air = AirState::NotAircraft;
};

struct FakeWorld : BlastWorld {
	std::map<int32_t, FakeUnit> units;
	float ground = 0;
	struct Add { int32_t unit; float amount; int32_t wd; };
	std::vector<Add> adds;
	std::vector<int32_t> neutral, destroyed, credited, logged, scorched, cargoFell;
	bool crashTakes = true;
	float shield = 0;      // what an enemy bubble around a falling unit would take
	int strikes = 0;
	float CrashShield(int32_t, const float (&)[3], float damage) override { if (shield > 0) ++strikes; return std::min(shield, damage); }
	float bubbleCentre[3] = {};   // the enemy bubble a falling unit may cross (CRASH-BOUNCE)
	float bubbleRadius = 0;
	int bounces = 0;
	float lastRetain = 0;
	// the adapter's crossing test on one bubble: prev outside, its segment reaching the surface takes min(shield, damage)
	float CrashBounce(int32_t, const float (&prev)[3], const float (&pos)[3], float damage, float retain) override {
		lastRetain = retain;
		if (!(bubbleRadius > 0) || !(shield > 0)) return 0;
		float dir[3], f[3];
		for (int i = 0; i < 3; ++i) {
			dir[i] = pos[i] - prev[i];
			f[i] = prev[i] - bubbleCentre[i];
		}
		const float a = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
		const float cc = f[0] * f[0] + f[1] * f[1] + f[2] * f[2] - bubbleRadius * bubbleRadius;
		if (!(a > 0) || !(cc > 0)) return 0;   // no step, or already inside: the inside strike, not a crossing
		const float b = 2.0f * (f[0] * dir[0] + f[1] * dir[1] + f[2] * dir[2]);
		const float disc = b * b - 4.0f * a * cc;
		if (disc < 0) return 0;
		const float t = (-b - std::sqrt(disc)) / (2.0f * a);
		if (!(t >= 0 && t <= 1)) return 0;
		++bounces;
		return std::min(shield, damage);
	}

	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Truce(int32_t, int32_t) override { return false; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; return true; }
	void UnitsInSphere(const float (&)[3], float, std::vector<int32_t>&) override {}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void AddDamage(int32_t u, float amount, int32_t, int32_t wd) override { adds.push_back({u, amount, wd}); }
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick&) override {}
	void HitEffect(int32_t, const float (&)[3]) override {}
	bool ProjectilePosition(int32_t, float (&)[3]) override { return false; }
	void ProjectileVelocity(int32_t, float (&v)[3]) override { v[0] = v[1] = v[2] = 0; }
	ProjectileAim Aim(int32_t) override { return {}; }
	int32_t SpawnChild(int32_t, const float (&)[3], const float (&)[3], int32_t, int32_t) override { return NONE; }
	void SetAim(int32_t, const ProjectileAim&) override {}
	bool SetWeave(int32_t, float, int32_t) override { return false; }
	void DeleteProjectile(int32_t) override {}
	void BurstProjectile(int32_t) override {}
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool BeingBuilt(int32_t u) override { return units.count(u) && !units[u].built; }
	float BuildProgress(int32_t u) override { return (units.count(u) && !units[u].built) ? 0.5f : 1.0f; }
	bool Transported(int32_t u) override { return units.count(u) && units[u].transported; }
	AirState Air(int32_t u) override { return units.count(u) ? units[u].air : AirState::NotAircraft; }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float GroundHeight(float, float) override { return ground; }
	bool StartCrash(int32_t u) override { if (crashTakes && units.count(u)) units[u].air = AirState::Crashing; return crashTakes; }
	void SetNeutral(int32_t u) override { neutral.push_back(u); }
	void StopOrder(int32_t) override {}
	void SensorsOff(int32_t) override {}
	void ShieldOff(int32_t) override {}
	void Destroy(int32_t u) override { destroyed.push_back(u); }
	bool CargoNoBlast(int32_t, int32_t) override { return false; }
	void CargoFall(int32_t u, int32_t, int32_t, int32_t) override { cargoFell.push_back(u); }
	int32_t ShieldBlast(const float (&)[3], float, float, int32_t, int32_t) override { return NONE; }
	float Shelter(int32_t, int32_t, float amount) override { return amount; }
	void CreditKill(int32_t attacker, float) override { credited.push_back(attacker); }
	void CrashTrail(int32_t) override {}
	void CrashBurst(const float (&)[3]) override {}
	void Scorch(const float (&)[3]) override { scorched.push_back(1); }
	void LogBlast(const BlastRecord& r) override { logged.push_back(r.unit); }
};

DamageConfig Config() {
	DamageConfig c;
	c.elmos_per_mu = 8;
	c.giant_tier = 4;
	c.armour = {{"heavy", {{"kinetic", 0.5f}}}};
	c.default_armour_class = "unassigned";
	c.death_blast_beat_s = 0.2f;
	c.land_death_to_wreck_s = 0.3f;
	c.structure_blasts = {{"T4-WALLS-X", 100, 2, 50, 4, ""}};
	c.blasts = {{"T4-AIR-GIANT-X", 300, 3, ""}};
	return c;
}

struct Fixture {
	explicit Fixture(int sps) : config(Config()) {
		armour.Build(config);
		damage.units.resize(6);
		damage.units[BIG].armourClass = armour.ClassIndex("heavy");
		for (int i : {TANK, PLANE, GIANTAIR, WALLS}) damage.units[i].armourClass = armour.ClassIndex("none");
		blasts.units.resize(6);
		BlastDefSource tank; tank.deathBlast = "40, 1.5"; tank.mobile = true; tank.mass = 100;
		blasts.units[TANK] = MakeBlastDef(tank, config, armour);
		BlastDefSource plane; plane.canFly = true; plane.mass = 50; plane.deathBlast = "10,1";
		blasts.units[PLANE] = MakeBlastDef(plane, config, armour);
		BlastDefSource giant; giant.code = "T4-AIR-GIANT-X"; giant.tier = 4; giant.aircraft = true; giant.mobile = true; giant.mass = 9000;
		blasts.units[GIANTAIR] = MakeBlastDef(giant, config, armour);
		BlastDefSource walls; walls.code = "T4-WALLS-X"; walls.tier = 4;
		blasts.units[WALLS] = MakeBlastDef(walls, config, armour);
		params = MakeBlastParams(config, sps, 77);
		state.Init(64);
	}
	BlastContext Cx() const { return {damage, blasts, armour, params}; }
	void Add(int32_t id, int32_t def, int32_t team, float x, float y = 0) { FakeUnit u; u.def = def; u.team = team; u.pos[0] = x; u.pos[1] = y; world.units[id] = u; }
	DamageConfig config;
	ArmourTable armour;
	DamageDefs damage;
	BlastDefs blasts;
	BlastParams params;
	BlastState state;
	FakeWorld world;
};

} // namespace

KT1_CASE("BLAST-DEF", "a def's blast: custom params first, then a structure's two zones, then the roster by code; a giant that does not move has none; a command unit none") {
	Fixture f(30);
	const BlastDef& t = f.blasts.units[TANK];
	KT1_CHECK(t.present); KT1_CHECK(t.kind == BlastKind::Death); KT1_CHECK_EQ(t.zone.damage, 40.0f); KT1_CHECK_EQ(t.zone.radius, 12.0f);
	KT1_CHECK(f.blasts.units[PLANE].air);
	const BlastDef& g = f.blasts.units[GIANTAIR];
	KT1_CHECK(g.present); KT1_CHECK(g.crash); KT1_CHECK(!g.air); KT1_CHECK_EQ(g.zone.radius, 24.0f);
	const BlastDef& w = f.blasts.units[WALLS];
	KT1_CHECK(w.kind == BlastKind::Structure); KT1_CHECK(w.hasAlso); KT1_CHECK_EQ(w.also.radius, 32.0f);
	BlastDefSource still; still.deathBlast = "10,1"; still.tier = 4;           // a giant that does not move: no kind
	KT1_CHECK(!MakeBlastDef(still, f.config, f.armour).present);
	BlastDefSource cmd; cmd.deathBlast = "10,1"; cmd.command = true;
	KT1_CHECK(!MakeBlastDef(cmd, f.config, f.armour).present);
	BlastDefSource bad; bad.deathBlast = "ten,1"; bad.code = "T4-AIR-GIANT-X";  // a bad custom param: none (no roster fall-back)
	KT1_CHECK(!MakeBlastDef(bad, f.config, f.armour).present);
	BlastDefSource typed; typed.deathBlast = "10, 1, kinetic";
	KT1_CHECK_EQ(MakeBlastDef(typed, f.config, f.armour).zone.damageType, f.armour.TypeIndex("kinetic"));
}

KT1_RATE_CASE("CMB-008-R5", "a death blast goes off a beat after the kill, hits every army within its radius (3-D, edge inside) with the armour multiplier, not itself") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	const int beat = std::max(0, std::min(static_cast<int>(std::floor(0.2f * sps + 0.5f)), static_cast<int>(std::floor(0.3f * sps)) - 1));
	KT1_CHECK_EQ(f.params.beatSteps, beat);
	f.Add(1, TANK, 0, 0);
	f.Add(2, TANK, 0, 12);                                                      // own army, on the edge
	f.Add(3, BIG, 1, 6);                                                        // heavy: half
	f.Add(4, TANK, 1, 13);                                                      // outside
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 100, f.world);
	if (f.params.beatSteps > 0) {
		KT1_CHECK(f.world.adds.empty());
		RunBlasts(f.state, f.Cx(), 100 + f.params.beatSteps - 1, f.world);
		KT1_CHECK(f.world.adds.empty());
		RunBlasts(f.state, f.Cx(), 100 + f.params.beatSteps, f.world);
	}
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 2);
	KT1_CHECK_EQ(f.world.adds[0].unit, 2); KT1_CHECK_EQ(f.world.adds[0].amount, 40.0f); KT1_CHECK_EQ(f.world.adds[0].wd, 77);
	KT1_CHECK_EQ(f.world.adds[1].unit, 3); KT1_CHECK_EQ(f.world.adds[1].amount, 20.0f);
	KT1_CHECK(f.world.logged.empty());                                          // a death blast is not logged
	KT1_CHECK_EQ(static_cast<int>(f.state.lastBlast.hits.size()), 2);
}

KT1_RATE_CASE("13-022-BEAT", "a def's own beat and death delay (T4DEATH): the blast waits its own beat, capped one step before its own removal") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	BlastDefSource own; own.deathBlast = "40, 1.5"; own.mobile = true; own.deathBeat = 2.3f; own.deathDelay = 3.9f;
	f.blasts.units[TANK] = MakeBlastDef(own, f.config, f.armour);
	const int beat = std::min(static_cast<int>(std::floor(2.3f * sps + 0.5f)), static_cast<int>(std::floor(3.9f * sps)) - 1);
	KT1_CHECK_EQ(BeatStepsFor(f.params, &f.blasts.units[TANK]), beat);
	KT1_CHECK_EQ(BeatStepsFor(f.params, nullptr), f.params.beatSteps);
	BlastDefSource capped; capped.deathBlast = "40, 1.5"; capped.mobile = true; capped.deathBeat = 2.3f;   // the config's delay caps it
	const BlastDef cd = MakeBlastDef(capped, f.config, f.armour);
	// std::max returns a reference to an argument. Keep the value alive across KT1_CHECK_EQ's statements.
	const int cappedBeat = std::max(0, static_cast<int>(std::floor(0.3f * sps)) - 1);
	KT1_CHECK_EQ(BeatStepsFor(f.params, &cd), cappedBeat);
	f.Add(1, TANK, 0, 0); f.Add(2, TANK, 1, 6);
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 100, f.world);
	RunBlasts(f.state, f.Cx(), 100 + beat - 1, f.world);
	KT1_CHECK(f.world.adds.empty());
	RunBlasts(f.state, f.Cx(), 100 + beat, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	BlastDefSource giant = own; giant.tier = 4;                                 // a walking giant (Ground blast) waits its own beat too
	f.blasts.units[TANK] = MakeBlastDef(giant, f.config, f.armour);
	KT1_CHECK(f.blasts.units[TANK].kind == BlastKind::Ground);
	f.world.adds.clear();
	f.Add(5, TANK, 0, 40); f.Add(6, TANK, 1, 46);
	BlastUnitDestroyed(f.state, f.Cx(), {5, TANK, 0, NONE, false, false}, 200, f.world);
	RunBlasts(f.state, f.Cx(), 200 + beat - 1, f.world);
	KT1_CHECK(f.world.adds.empty());
	RunBlasts(f.state, f.Cx(), 200 + beat, f.world);
	KT1_CHECK(!f.world.adds.empty());
}

KT1_CASE("CMB-008-NOBLAST", "no blast for a unit removed, an unfinished unit or a removal") {
	Fixture f(30);
	f.params.beatSteps = 0;
	f.Add(1, TANK, 0, 0); f.Add(2, TANK, 1, 4);
	MarkNoBlast(f.state, 1);
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 5, f.world);
	f.world.units[1].built = false;
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 6, f.world);
	f.world.units[1].built = true;
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, true, false}, 7, f.world);
	KT1_CHECK(f.world.adds.empty());
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 8, f.world);   // the mark was used once
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
}

KT1_CASE("SPC-014-R6", "a giant structure's two zones go off at once and add; the blast is logged") {
	Fixture f(30);
	f.Add(1, WALLS, 0, 0); f.Add(2, TANK, 1, 10); f.Add(3, TANK, 1, 30);
	BlastUnitDestroyed(f.state, f.Cx(), {1, WALLS, 0, NONE, false, false}, 5, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 3);                     // 2 in both zones, 3 in the outer only
	KT1_CHECK_EQ(static_cast<int>(f.state.lastBlast.hits.size()), 2);
	KT1_CHECK_EQ(f.state.lastBlast.hits[0].amount, 150.0f);
	KT1_CHECK_EQ(f.state.lastBlast.radius, 32.0f);
	KT1_CHECK_EQ(static_cast<int>(f.world.logged.size()), 1);
}

KT1_CASE("MOV-014-R1-R7", "an aircraft's killing hit in flight starts its fall: cargo, crash, credit, neutral; contact is its blast; water contact destroys it") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	f.Add(9, TANK, 1, 100);
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	KT1_CHECK(f.state.falling.Contains(1));
	KT1_CHECK_EQ(static_cast<int>(f.world.cargoFell.size()), 1);
	KT1_CHECK_EQ(static_cast<int>(f.world.credited.size()), 1);
	KT1_CHECK_EQ(static_cast<int>(f.world.neutral.size()), 1);
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 11, f.world);   // already falling
	KT1_CHECK_EQ(static_cast<int>(f.world.credited.size()), 1);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;                           // over water at the surface
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.destroyed.size()), 1);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	KT1_CHECK(f.world.scorched.empty());                                        // no scorch on water
	BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, false}, 41, f.world);
	KT1_CHECK(!f.state.falling.Contains(1));
	KT1_CHECK(f.state.lastBlast.step == 40);                                    // the contact was its death blast
	Fixture g(30);
	g.Add(1, PLANE, 0, 0, 50); g.world.units[1].air = AirState::Flying; g.world.units[1].hp = 0;
	g.world.crashTakes = false;                                                  // the crash is not taken: it dies here
	BlastUnitDamaged(g.state, g.Cx(), {1, PLANE, 0, 9, 1, false}, 10, g.world);
	KT1_CHECK(!g.state.falling.Contains(1));
}

KT1_CASE("BLAST-CRASH-SHIELD", "a falling aircraft strikes a shield once; its crash blast loses what the shield took") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	f.world.shield = 4;
	RunBlasts(f.state, f.Cx(), 11, f.world);
	RunBlasts(f.state, f.Cx(), 12, f.world);
	KT1_CHECK_EQ(f.world.strikes, 1);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 6.0f);
}

KT1_CASE("CRASH-BOUNCE", "a falling plane crossing an enemy bubble bounces once (MOV-014): the shield takes its capped share, the later water blast loses it, and neither a second bounce nor an inside strike follows") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	KT1_CHECK(f.state.falling.Contains(1));
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 10; f.world.shield = 4;
	f.world.units[1].pos[1] = 25;   // the step from 50 crosses the surface at 30
	RunBlasts(f.state, f.Cx(), 11, f.world);
	KT1_CHECK_EQ(f.world.bounces, 1);
	KT1_CHECK_EQ(f.world.lastRetain, 0.52f);
	KT1_CHECK(f.state.airFall[f.state.marked.SlotOf(1)].bounced);
	KT1_CHECK_EQ(f.state.airFall[f.state.marked.SlotOf(1)].shielded, 4.0f);
	f.world.units[1].pos[1] = 50;   // back out...
	RunBlasts(f.state, f.Cx(), 12, f.world);
	f.world.units[1].pos[1] = 25;   // ...and across the surface again: no second bounce
	RunBlasts(f.state, f.Cx(), 13, f.world);
	KT1_CHECK_EQ(f.world.bounces, 1);
	KT1_CHECK_EQ(f.world.strikes, 0);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 6.0f);
}

KT1_CASE("CRASH-BOUNCE-GIANT", "a giant aircraft is exempt (MOV-014): a bubble on its worked-out fall path changes nothing and its blast is the full worked-out one") {
	Fixture f(30);
	f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying;
	f.Add(2, TANK, 1, 0);
	f.world.bubbleCentre[1] = 50; f.world.bubbleRadius = 60; f.world.shield = 1000;
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
	KT1_CHECK(!f.state.falling.Contains(1));
	KT1_CHECK_EQ(static_cast<int>(f.state.falls.size()), 1);
	const float g = f.params.fallGravity;
	int n = 0; float y = 100, vy = 0;   // the same fall, worked here
	while (true) { ++n; const float sy = vy - 0.5f * g; vy -= g; if (y + sy <= 0) break; y += sy; }
	RunBlasts(f.state, f.Cx(), 10 + n, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::CrashWorkedOut);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 300.0f);
	KT1_CHECK_EQ(f.world.bounces, 0);
	KT1_CHECK_EQ(f.world.strikes, 0);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	KT1_CHECK_EQ(f.world.adds[0].amount, 300.0f);
}

KT1_CASE("CRASH-BOUNCE-ABSORB", "a bubble taking all of a falling plane's crash damage (MOV-014): it still bounces, and the fall impact has no blast") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 10; f.world.shield = 25;   // takes all 10 of the crash damage
	f.world.units[1].pos[1] = 25;
	RunBlasts(f.state, f.Cx(), 11, f.world);
	KT1_CHECK_EQ(f.world.bounces, 1);
	KT1_CHECK_EQ(f.state.airFall[f.state.marked.SlotOf(1)].shielded, 10.0f);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 0.0f);
	KT1_CHECK(f.world.adds.empty());
}

KT1_CASE("CRASH-CONTACT-SHIELD", "02-051: the contact of a crash a shield took whole records that damage, so a felling hit sees none left; a partial shield leaves the rest") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	f.world.shield = 25;   // takes all 10 of the crash damage
	RunBlasts(f.state, f.Cx(), 11, f.world);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	const CrashContact& c = f.state.crashContact[f.state.marked.SlotOf(1)];
	const BlastDef* e = f.blasts.Unit(PLANE);
	KT1_CHECK(c.set);
	KT1_CHECK_EQ(c.step, 40);
	KT1_CHECK_EQ(c.shielded, 10.0f);
	KT1_CHECK(e != nullptr && e->present);
	KT1_CHECK(c.shielded >= e->zone.damage);   // the check KT1PlantFall's felling guard makes
	Fixture g(30);   // the shield takes part: crash damage is left, so the crash still fells
	g.Add(1, PLANE, 0, 0, 50); g.world.units[1].air = AirState::Flying; g.world.units[1].hp = 0;
	BlastUnitDamaged(g.state, g.Cx(), {1, PLANE, 0, 9, 1, false}, 10, g.world);
	g.world.shield = 4;
	RunBlasts(g.state, g.Cx(), 11, g.world);
	g.world.units[1].pos[1] = 0; g.world.ground = -5;
	RunBlasts(g.state, g.Cx(), 40, g.world);
	const CrashContact& d = g.state.crashContact[g.state.marked.SlotOf(1)];
	const BlastDef* ge = g.blasts.Unit(PLANE);
	KT1_CHECK(d.set);
	KT1_CHECK_EQ(d.shielded, 4.0f);
	KT1_CHECK(ge != nullptr && d.shielded < ge->zone.damage);
}

KT1_CASE("CRASH-BOUNCE-REMAINING", "a wreck that struck a bubble from inside and then crosses a surface (MOV-014): the bounce charge is capped by the crash damage remaining and adds to the first strike") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 25); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;   // inside the bubble below
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 10; f.world.shield = 4;
	RunBlasts(f.state, f.Cx(), 11, f.world);   // inside from the start: the inside strike, no bounce
	KT1_CHECK_EQ(f.world.bounces, 0);
	KT1_CHECK_EQ(f.world.strikes, 1);
	KT1_CHECK_EQ(f.state.airFall[f.state.marked.SlotOf(1)].shielded, 4.0f);
	f.world.units[1].pos[1] = 50;              // out through the surface: leaving is no crossing, and no second strike
	RunBlasts(f.state, f.Cx(), 12, f.world);
	KT1_CHECK_EQ(f.world.bounces, 0);
	KT1_CHECK_EQ(f.world.strikes, 1);
	f.world.units[1].pos[1] = 25;              // back across the surface: the bounce takes its share of the 6 left
	RunBlasts(f.state, f.Cx(), 13, f.world);
	KT1_CHECK_EQ(f.world.bounces, 1);
	KT1_CHECK_EQ(f.world.strikes, 1);
	KT1_CHECK_EQ(f.state.airFall[f.state.marked.SlotOf(1)].shielded, 8.0f);
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 2.0f);
}

KT1_RATE_CASE("SPC-014-R3", "a giant aircraft without a fall of its own, killed in flight: its landing is worked out and the blast goes off there") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying;
	f.world.units[1].vel[0] = 2;
	f.Add(2, TANK, 1, 0);
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.state.falls.size()), 1);
	const float g = f.params.fallGravity;
	int n = 0; float y = 100, vy = 0;                                           // the same fall, worked here
	while (true) { ++n; const float sy = vy - 0.5f * g; vy -= g; if (y + sy <= 0) break; y += sy; }
	KT1_CHECK_EQ(f.state.falls[0].atStep, 10 + n);
	KT1_CHECK_EQ(f.state.falls[0].pos[0], 2.0f * n);
	RunBlasts(f.state, f.Cx(), 10 + n, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::CrashWorkedOut);
	KT1_CHECK_EQ(f.state.work, 1);
}

KT1_CASE("AIR-CRASH-DAMAGE", "air-crash-damage: a bomber with no custom blast takes its roster code's impact (the original's DeathImpact: bomber 100, radius 1) and hits a unit under its contact") {
	Fixture f(30);
	f.config.blasts.push_back({"T1-AIR-BOMB-A", 100, 1, ""});
	BlastDefSource bomber; bomber.code = "T1-AIR-BOMB-A"; bomber.tier = 1; bomber.canFly = true; bomber.aircraft = true; bomber.mobile = true; bomber.mass = 50;
	f.blasts.units[PLANE] = MakeBlastDef(bomber, f.config, f.armour);
	const BlastDef& b = f.blasts.units[PLANE];
	KT1_CHECK(b.present); KT1_CHECK(b.air); KT1_CHECK_EQ(b.zone.damage, 100.0f); KT1_CHECK_EQ(b.zone.radius, 8.0f);
	f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	f.Add(2, TANK, 1, 4);                                                       // under the contact, inside 1 map unit
	f.Add(3, TANK, 1, 20);                                                      // outside
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
	KT1_CHECK(f.world.adds.empty());                                            // nothing while it falls
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 100.0f);
	bool hit2 = false, hit3 = false;
	for (const auto& a : f.world.adds) { hit2 |= a.unit == 2 && a.amount == 100.0f; hit3 |= a.unit == 3; }
	KT1_CHECK(hit2); KT1_CHECK(!hit3);
}
