/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/BlastState.h (step S21), engine-free: death_blast.lua and spc_death.lua ForDef as the Lua has them.
// Fixture values are invented (DESIGN), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Shields/ShieldState.h"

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
	float progress = 0.5f;          // while not built
	AirState air = AirState::NotAircraft;
};

struct FakeWorld : BlastWorld {
	std::map<int32_t, FakeUnit> units;
	float ground = 0;
	struct Add { int32_t unit; float amount; int32_t wd; };
	std::vector<Add> adds;
	std::vector<int32_t> neutral, destroyed, credited, logged, scorched, cargoFell;
	bool crashTakes = true;
	std::vector<int32_t> pads;                   // the aircraft on a pad: the script move type, so no air state of their own
	bool LeavePad(int32_t u) override { if (std::erase(pads, u) == 0) return false; units[u].air = AirState::Flying; return true; }
	float shield = 0;      // what the bubble would take
	float facing[2] = {0, 1};   // every unit faces +z
	bool Facing(int32_t u, float (&d)[2]) override { if (!units.count(u)) return false; d[0] = facing[0]; d[1] = facing[1]; return true; }
	int crosses = 0;
	float CrashCross(int32_t u, const float (&prev)[3], const float (&pos)[3], float damage) override {
		const int before = bounces;
		const float take = CrashBounce(u, prev, pos, damage, 0);
		if (bounces != before) { bounces = before; ++crosses; }
		return take;
	}
	float bubbleCentre[3] = {};   // the bubble a falling unit may cross (CRASH-BOUNCE)
	float bubbleRadius = 0;
	int bounces = 0;
	float lastRetain = 0;
	// the adapter's crossing test on one bubble: a segment that reaches the surface, from outside or inside, takes min(shield, damage)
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
		if (!(a > 0)) return 0;
		const float b = 2.0f * (f[0] * dir[0] + f[1] * dir[1] + f[2] * dir[2]);
		const float disc = b * b - 4.0f * a * cc;
		if (disc < 0) return 0;
		const float t = (-b + (cc > 0 ? -1.0f : 1.0f) * std::sqrt(disc)) / (2.0f * a);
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
	float body = 0;                              // every unit a ball of this radius, as the engine's blast query meets it; 0: a point
	void UnitsInBlast(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		if (!(body > 0)) { BlastWorld::UnitsInBlast(p, r, out); return; }
		out.clear();
		for (auto& [id, u] : units) {
			const float dx = u.pos[0] - p[0], dy = u.pos[1] - p[1], dz = u.pos[2] - p[2];
			if (std::sqrt(dx * dx + dy * dy + dz * dz) <= r + body) out.push_back(id);
		}
	}
	bool allArea = true;            // every unit was hit as part of an area
	void AddDamage(int32_t u, float amount, int32_t, int32_t wd) override { adds.push_back({u, amount, wd}); allArea = allArea && AreaHit::On(u); }
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick&) override {}
	void HitEffect(int32_t, const float (&)[3], KT1::Core::Projectiles::HitEnd) override {}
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
	float BuildProgress(int32_t u) override { return (units.count(u) && !units[u].built) ? units[u].progress : 1.0f; }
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
	bool bubbles = false;                        // every blast is stopped by a bubble
	int bubblesAsked = 0;
	int32_t ShieldBlast(const float (&)[3], float, float, int32_t, int32_t) override { ++bubblesAsked; return bubbles ? 1 : NONE; }
	float Shelter(int32_t, int32_t, float amount) override { return bubbles ? 0 : amount; }
	struct FeatureHit { float x, radius, amount; int32_t wd; bool byPosition; int32_t shelter; };
	std::vector<FeatureHit> featureHits;
	void DamageFeaturesInBlast(const float (&p)[3], float r, float d, int32_t wd, bool byPosition, int32_t shelter) override { featureHits.push_back({p[0], r, d, wd, byPosition, shelter}); }
	void CreditKill(int32_t, int32_t, int32_t attacker, float) override { credited.push_back(attacker); }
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

KT1_CASE("BLAST-CARGO", "MO10b: a death blast reaches cargo hanging under a transport as it does the transport (CDamage.cpp:850-900)") {
	Fixture f(30);
	f.Add(1, WALLS, 0, 0); f.Add(2, TANK, 1, 10); f.Add(3, TANK, 1, 10);
	f.world.units[3].transported = true;
	BlastUnitDestroyed(f.state, f.Cx(), {1, WALLS, 0, NONE, false, false}, 5, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.state.lastBlast.hits.size()), 2);
	KT1_CHECK_EQ(f.state.lastBlast.hits[1].amount, f.state.lastBlast.hits[0].amount);
	KT1_CHECK(f.world.allArea);
}

KT1_CASE("CO16-NUKE-DEATH", "a two-zone structure's death passes through bubbles (DeathNukeWeapon.lua:57-58, NukeDamage.lua:30-31, DamageArea.lua); any other death blast is stopped") {
	Fixture f(30);
	f.world.bubbles = true;
	KT1_CHECK(f.blasts.units[WALLS].passesBubbles && !f.blasts.units[TANK].passesBubbles);
	f.Add(1, WALLS, 0, 0); f.Add(2, TANK, 1, 10);
	BlastUnitDestroyed(f.state, f.Cx(), {1, WALLS, 0, NONE, false, false}, 5, f.world);
	KT1_CHECK_EQ(f.world.bubblesAsked, 0);
	KT1_CHECK_EQ(static_cast<int>(f.state.lastBlast.hits.size()), 1);
	KT1_CHECK_EQ(f.state.lastBlast.hits[0].amount, 150.0f);
	Fixture g(30);
	g.world.bubbles = true;
	g.Add(1, TANK, 0, 0); g.Add(2, TANK, 1, 10);
	BlastUnitDestroyed(g.state, g.Cx(), {1, TANK, 0, NONE, false, false}, 5, g.world);
	RunBlasts(g.state, g.Cx(), 5 + g.params.beatSteps, g.world);
	KT1_CHECK_EQ(g.world.bubblesAsked, 1);
	KT1_CHECK(g.world.adds.empty());
}

KT1_CASE("CO16-NUKE-REACH", "a nuclear death hits a unit whose position is within the radius (lua/sim/DamageArea.lua:18), any other death blast every body it touches (moho/sim/CDamage.cpp:850-864)") {
	Fixture f(30);                                                               // two zones: 100 within 16, 50 within 32
	f.world.body = 8;
	f.Add(1, WALLS, 0, 0); f.Add(2, TANK, 1, 10); f.Add(3, TANK, 1, 20); f.Add(4, TANK, 1, 38);
	BlastUnitDestroyed(f.state, f.Cx(), {1, WALLS, 0, NONE, false, false}, 5, f.world);
	const auto Took = [](const FakeWorld& w, int32_t u) {
		float sum = 0;
		for (const FakeWorld::Add& a : w.adds) if (a.unit == u) sum += a.amount;
		return sum;
	};
	KT1_CHECK_EQ(Took(f.world, 2), 150.0f);
	KT1_CHECK_EQ(Took(f.world, 3), 50.0f);                                       // its body touches the inner zone too
	KT1_CHECK_EQ(Took(f.world, 4), 0.0f);                                        // only its body touches the outer zone
	Fixture g(30);                                                               // the tank's own blast: 40 within 12
	g.world.body = 8;
	g.Add(1, TANK, 0, 0); g.Add(2, TANK, 1, 18);
	BlastUnitDestroyed(g.state, g.Cx(), {1, TANK, 0, NONE, false, false}, 5, g.world);
	RunBlasts(g.state, g.Cx(), 5 + g.params.beatSteps, g.world);
	KT1_CHECK_EQ(Took(g.world, 2), 40.0f);
}

KT1_CASE("DS-000259", "a blast with friendly off (DamageFriendly=false) spares the dying unit's team; the default blast hits every army") {
	Fixture f(30);
	f.config.blasts.push_back({"T2-LAND-SUICIDE-X", 100, 3, "", false});
	BlastDefSource beetle; beetle.code = "T2-LAND-SUICIDE-X"; beetle.mobile = true;
	f.blasts.units[TANK] = MakeBlastDef(beetle, f.config, f.armour);
	KT1_CHECK(!f.blasts.units[TANK].zone.friendly);
	f.Add(1, TANK, 0, 0); f.Add(2, TANK, 0, 10); f.Add(3, TANK, 1, 10);       // the beetle, an own unit, an enemy
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 5, f.world);
	KT1_CHECK(f.world.adds.empty());
	RunBlasts(f.state, f.Cx(), 5 + f.params.beatSteps, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	KT1_CHECK_EQ(f.world.adds[0].unit, 3);
	KT1_CHECK_EQ(static_cast<int>(f.state.lastBlast.hits.size()), 1);
	Fixture g(30);                                                               // the tank's own "40, 1.5" blast: every army
	g.Add(1, TANK, 0, 0); g.Add(2, TANK, 0, 10); g.Add(3, TANK, 1, 10);
	KT1_CHECK(g.blasts.units[TANK].zone.friendly);
	BlastUnitDestroyed(g.state, g.Cx(), {1, TANK, 0, NONE, false, false}, 5, g.world);
	KT1_CHECK(g.world.adds.empty());
	RunBlasts(g.state, g.Cx(), 5 + g.params.beatSteps, g.world);
	KT1_CHECK_EQ(static_cast<int>(g.world.adds.size()), 2);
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

KT1_CASE("VET-NONENEMY-CRASH", "DS-000180: an aircraft killed in flight by a friend or by nobody pays its damagers once; only an enemy is its killer on record") {
	for (const int32_t attacker : {NONE, 1, 8, 9}) {                             // nobody, itself, a friend, an enemy
		Fixture f(30);
		f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
		f.Add(8, TANK, 0, 100); f.Add(9, TANK, 1, 100);
		const int32_t team = attacker == NONE ? NONE : (attacker == 9 ? 1 : 0);
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, attacker, team, false}, 10, f.world);
		KT1_CHECK(f.state.falling.Contains(1));
		KT1_CHECK_EQ(static_cast<int>(f.world.credited.size()), 1);
		KT1_CHECK_EQ(f.world.credited[0], attacker == 9 ? 9 : NONE);
		const auto slot = f.state.marked.SlotOf(1);
		KT1_CHECK(slot != KT1::Core::DenseIndex::NONE && f.state.crashKill[slot].set == (attacker == 9));
	}
}

KT1_CASE("CRASH-INSIDE", "a plane shot down inside a bubble strikes it only where its fall goes out through the surface, once; one that stays inside keeps its whole blast (inference: faf-re projectile/Projectile.cpp:1600-1671 tests the tick's segment, and the library's segment and sphere test, not read, is taken to report surface crossings only)") {
	for (const bool out : {false, true}) {
		Fixture f(30);
		f.world.bubbleCentre[1] = 50; f.world.bubbleRadius = out ? 30 : 80; f.world.shield = 4;
		f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
		f.world.units[1].pos[1] = 45;
		RunBlasts(f.state, f.Cx(), 11, f.world);
		KT1_CHECK_EQ(f.world.bounces, 0);
		f.world.units[1].pos[1] = 15;                                            // under the small one's surface at 20
		RunBlasts(f.state, f.Cx(), 12, f.world);
		KT1_CHECK_EQ(f.world.bounces, out ? 1 : 0);
		f.world.units[1].pos[1] = 0; f.world.ground = -5;
		RunBlasts(f.state, f.Cx(), 40, f.world);
		KT1_CHECK_EQ(f.world.bounces, out ? 1 : 0);
		KT1_CHECK_EQ(f.state.lastBlast.damage, out ? 6.0f : 10.0f);
	}
}

KT1_CASE("CRASH-BOUNCE", "a falling plane crossing an enemy bubble bounces once (MOV-014): the shield takes its capped share, the later water blast loses it, and no second bounce follows") {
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
	f.world.units[1].pos[1] = 0; f.world.ground = -5;
	RunBlasts(f.state, f.Cx(), 40, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 6.0f);
}

KT1_CASE("CRASH-BOUNCE-TRANSPORT", "a falling transport strikes a bubble once and falls on without a bounce; the gunship that can carry bounces (projectiles/ShieldCollider/ShieldCollider_script.lua:103-146)") {
	for (const bool gunship : {false, true}) {
		Fixture f(30);
		BlastDefSource src; src.code = gunship ? "T2-AIR-GUN-A" : "T1-AIR-TRANS-A"; src.transport = src.canFly = true;
		KT1_CHECK_EQ(MakeBlastDef(src, f.config, f.armour).bounces, gunship);
		f.blasts.units[PLANE].bounces = gunship;
		f.Add(1, PLANE, 0, 0, 50); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
		f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 10; f.world.shield = 4;
		f.world.units[1].pos[1] = 25;
		RunBlasts(f.state, f.Cx(), 11, f.world);
		KT1_CHECK_EQ(f.world.bounces, gunship ? 1 : 0);
		KT1_CHECK_EQ(f.world.crosses, gunship ? 0 : 1);
		f.world.units[1].pos[1] = 50;
		RunBlasts(f.state, f.Cx(), 12, f.world);
		f.world.units[1].pos[1] = 25;
		RunBlasts(f.state, f.Cx(), 13, f.world);
		KT1_CHECK_EQ(f.world.bounces + f.world.crosses, 1);                       // one strike a fall
		f.world.units[1].pos[1] = 0; f.world.ground = -5;
		RunBlasts(f.state, f.Cx(), 40, f.world);
		KT1_CHECK_EQ(f.state.lastBlast.damage, 6.0f);                             // the ground takes the rest
	}
}

KT1_CASE("CRASH-BOUNCE-GIANT", "a giant aircraft is exempt from the bounce (MOV-014): with no shield up its blast is the full worked-out one") {
	Fixture f(30);
	f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying;
	f.Add(2, TANK, 1, 0);
	f.world.bubbleCentre[1] = 50; f.world.bubbleRadius = 60; f.world.shield = 0;   // DS-000022: a shield up is struck
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
	KT1_CHECK(!f.state.falling.Contains(1));
	KT1_CHECK_EQ(static_cast<int>(f.state.falls.size()), 1);
	const float g = f.params.fallGravity;
	int n = 0; float y = 100, vy = 0;   // the same fall, worked here
	while (true) { ++n; const float sy = vy - 0.5f * g; vy -= g; if (y + sy <= 0) break; y += sy; }
	RunBlasts(f.state, f.Cx(), 10 + n, f.world);
	KT1_CHECK(f.state.lastBlast.kind == BlastKind::CrashWorkedOut);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 300.0f);
	KT1_CHECK_EQ(f.world.bounces + f.world.crosses, 0);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	KT1_CHECK_EQ(f.world.adds[0].amount, 300.0f);
}

KT1_CASE("BLAST-GIANT-LANDED", "MO8d: a giant aircraft killed on the ground does not blast (AirUnit.lua:181-183)") {
	Fixture f(30);
	f.Add(1, GIANTAIR, 0, 0, 0);
	f.Add(2, TANK, 1, 0);
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
	RunBlasts(f.state, f.Cx(), 10 + 1000, f.world);
	KT1_CHECK(f.world.adds.empty() && f.state.falls.empty() && f.state.beats.empty());
}

KT1_RATE_CASE("BLAST-AIR-LANDED", "an aircraft killed on the ground does not blast; a landed transport does, and so does one taking off (AirUnit.lua:181-183; INFERENCE: every state but landed is the original's air layer)") {
	enum Way { LANDED, TRANSPORT, TAKING_OFF, TOLD_TO_RISE, LAND_UNIT };
	for (const Way way : {LANDED, TRANSPORT, TAKING_OFF, TOLD_TO_RISE, LAND_UNIT}) {
		Fixture f(testCase.StepsPerSecond());
		if (way == TRANSPORT) {
			BlastDefSource src; src.canFly = src.mobile = src.transport = true; src.deathBlast = "10,1";
			f.blasts.units[PLANE] = MakeBlastDef(src, f.config, f.armour);
		}
		const int32_t def = way == LAND_UNIT ? TANK : PLANE;
		f.Add(1, def, 0, 0);
		f.Add(2, TANK, 1, 4);
		f.world.units[1].hp = 0;
		f.world.units[1].air = way == LAND_UNIT ? AirState::NotAircraft : way == TAKING_OFF ? AirState::Flying : way == TOLD_TO_RISE ? AirState::Rising : AirState::Landed;
		BlastUnitDamaged(f.state, f.Cx(), {1, def, 0, 9, 1, false}, 10, f.world);
		KT1_CHECK(f.state.falling.Empty());                                          // on the ground: no fall
		BlastUnitDestroyed(f.state, f.Cx(), {1, def, 0, NONE, false, false}, 10, f.world);
		RunBlasts(f.state, f.Cx(), 10 + 1000, f.world);
		KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), way == LANDED || way == TOLD_TO_RISE ? 0 : 1);   // told to rise: not off the ground yet (L21991)
		KT1_CHECK(f.state.beats.empty() && f.state.falls.empty());
	}
}

KT1_RATE_CASE("BLAST-AIR-DROP", "a landed transport blasts after the fall from its drop height in whole ticks, at least one, whatever the common beat is (ShieldCollider_script.lua; INFERENCE: the ticks)") {
	const int sps = testCase.StepsPerSecond();
	for (const auto& [drop, ticks] : {std::pair{0.0f, 1}, std::pair{-0.5f, 1}, std::pair{0.02f, 1}, std::pair{0.03f, 2}, std::pair{0.898f, 7}}) {   // g 4.9 mu/s2
		Fixture f(sps);
		f.config.fall_gravity_mu_s2 = 4.9f; f.params = MakeBlastParams(f.config, sps, 77);
		BlastDefSource src; src.canFly = src.mobile = src.transport = true; src.deathBlast = "10,1"; src.deathDrop = drop;
		f.blasts.units[PLANE] = MakeBlastDef(src, f.config, f.armour);
		f.Add(1, PLANE, 0, 0);
		f.Add(2, TANK, 1, 4);
		f.world.units[1].hp = 0; f.world.units[1].air = AirState::Landed;
		BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, false}, 10, f.world);
		const int wait = std::max(1, static_cast<int>(std::floor(ticks * 0.1f * sps + 0.5f)));
		RunBlasts(f.state, f.Cx(), 10 + wait - 1, f.world);
		KT1_CHECK(f.world.adds.empty());
		RunBlasts(f.state, f.Cx(), 10 + wait, f.world);
		KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	}
}

KT1_CASE("BLAST-AIR-PAD", "an aircraft killed on a pad is let go of and falls: no blast at the kill, one where it lands, however low the pad; one that lives stays on it (unit/core/Unit.cpp:16295-16301, CUnitMotion.cpp:1634-1680)") {
	for (const float height : {0.5f, 20.0f}) {
		Fixture f(30);
		f.Add(1, PLANE, 0, 0, height);
		f.Add(2, TANK, 1, 4);
		f.world.pads = {1};
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 9, f.world);    // hit, not killed
		KT1_CHECK_EQ(static_cast<int>(f.world.pads.size()), 1);
		KT1_CHECK(f.state.falling.Empty());
		f.world.units[1].hp = 0;
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, 9, 1, false}, 10, f.world);
		KT1_CHECK(f.world.pads.empty());
		KT1_CHECK(f.state.falling.Contains(1));
		RunBlasts(f.state, f.Cx(), 11, f.world);
		KT1_CHECK(f.world.adds.empty() && f.state.beats.empty());
		f.world.units[1].pos[1] = 0;
		BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, true}, 25, f.world);   // the engine's crash: ground contact
		KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
		KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
		KT1_CHECK_EQ(f.state.lastBlast.step, 25);
	}
}

KT1_CASE("BLAST-AIR-SELFD", "a self-destruct is a kill: an aircraft in flight or on a pad falls and blasts where it lands, whatever its health; one on the ground does not fall (lua/selfdestruct.lua:13-20; unit/core/Unit.cpp:16295-16301)") {
	for (const bool pad : {false, true}) {
		Fixture f(30);
		f.Add(1, PLANE, 0, 0, pad ? 0.5f : 100.0f); f.world.units[1].air = AirState::Flying;
		f.Add(2, TANK, 1, 4);
		if (pad) f.world.pads = {1};
		BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, NONE, NONE, false, true}, 10, f.world);
		KT1_CHECK(f.world.units[1].hp > 0 && f.world.pads.empty());
		KT1_CHECK(f.state.falling.Contains(1));
		RunBlasts(f.state, f.Cx(), 11, f.world);
		KT1_CHECK(f.world.adds.empty() && f.state.beats.empty());
		f.world.units[1].pos[1] = 0;
		BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, true}, 25, f.world);
		KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
		KT1_CHECK(f.state.lastBlast.kind == BlastKind::FallImpact);
	}
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 0); f.world.units[1].air = AirState::Landed;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, NONE, NONE, false, true}, 10, f.world);
	KT1_CHECK(f.state.falling.Empty());
}

KT1_CASE("BLAST-AIR-POD", "a flying builder is no AirUnit: shot down or killed it dies where it is, with no fall and no crash blast; the giant that builds aircraft falls (lua/sim/units/ConstructionUnit.lua:26, AirUnit.lua:104-119, 174)") {
	for (const bool builds : {false, true}) {
		for (const bool killed : {false, true}) {
			Fixture f(30);
			BlastDefSource src; src.canFly = src.aircraft = src.mobile = true; src.deathBlast = "10,1"; src.builds = builds;
			f.blasts.units[PLANE] = MakeBlastDef(src, f.config, f.armour);
			f.Add(1, PLANE, 0, 0, 100); f.world.units[1].air = AirState::Flying;
			if (!killed) f.world.units[1].hp = 0;
			BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, NONE, NONE, false, killed}, 10, f.world);
			KT1_CHECK_EQ(f.state.falling.Contains(1), !builds);
			if (!builds) continue;
			BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, false}, 10, f.world);
			RunBlasts(f.state, f.Cx(), 1000, f.world);
			KT1_CHECK(f.world.adds.empty() && f.state.beats.empty() && f.state.falls.empty());
		}
	}
	Fixture f(30);
	BlastDefSource giant; giant.canFly = giant.aircraft = giant.mobile = giant.builds = true; giant.tier = 4; giant.deathBlast = "10,1"; giant.deathCrash = true;
	KT1_CHECK(MakeBlastDef(giant, f.config, f.armour).crash);
}

KT1_CASE("CRASH-SHIELD-GIANT", "DS-000022: a giant killed inside a bubble strikes it where its fall goes out through the surface, with no bounce, and its blast loses the share; one whose fall ends inside does not strike") {
	for (const bool out : {false, true}) {
		Fixture f(30);
		f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying;
		f.Add(2, TANK, 1, 0);
		f.world.bubbleCentre[1] = out ? 60 : 50; f.world.bubbleRadius = out ? 45 : 60; f.world.shield = 100;
		BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
		RunBlasts(f.state, f.Cx(), 10 + 1000, f.world);
		KT1_CHECK(f.state.lastBlast.kind == BlastKind::CrashWorkedOut);
		KT1_CHECK_EQ(f.world.crosses, out ? 1 : 0);
		KT1_CHECK_EQ(f.world.bounces, 0);
		KT1_CHECK_EQ(f.state.lastBlast.damage, out ? 200.0f : 300.0f);
		KT1_CHECK_EQ(f.world.adds[0].amount, out ? 200.0f : 300.0f);
	}
}

KT1_CASE("CRASH-SHIELD-SHARE", "DS-000022: a crash strike takes its damage up to a fifth of the bubble's max health, as FAF ShieldCollider") {
	using KT1::Core::Shields::CrashShieldTake;
	KT1_CHECK_EQ(CrashShieldTake(1000.0f, 500.0f), 100.0f);   // capped by 20% of max
	KT1_CHECK_EQ(CrashShieldTake(50.0f, 500.0f), 50.0f);      // all of a small crash
	KT1_CHECK_EQ(CrashShieldTake(300.0f, 0.0f), 0.0f);
}

KT1_CASE("CRASH-SHIELD-GIANT-PATH", "DS-000022: a dead giant's worked-out fall strikes a bubble it crosses on the way down, once") {
	Fixture f(30);
	f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying;
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 30; f.world.shield = 100;   // below it, not around it
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, false}, 10, f.world);
	KT1_CHECK_EQ(f.world.crosses, 1);
	RunBlasts(f.state, f.Cx(), 10 + 1000, f.world);
	KT1_CHECK_EQ(f.state.lastBlast.damage, 200.0f);
	KT1_CHECK_EQ(f.world.bounces, 0);
}

KT1_CASE("CRASH-SHIELD-GIANT-MIDFALL", "DS-000022: a crashing giant with a fall of its own strikes the bubble its fall reaches, mid-fall and once, with no bounce") {
	Fixture f(30);
	f.blasts.units[GIANTAIR].fall = true;
	f.Add(1, GIANTAIR, 0, 0, 100); f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 30; f.world.shield = 100;
	BlastUnitDamaged(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, NONE, false}, 10, f.world);
	KT1_CHECK(f.state.giants.Contains(1));
	KT1_CHECK_EQ(f.world.crosses, 0);   // outside the bubble as it starts
	f.world.units[1].pos[1] = 60; RunBlasts(f.state, f.Cx(), 11, f.world);
	KT1_CHECK_EQ(f.world.crosses, 0);
	f.world.units[1].pos[1] = 40; RunBlasts(f.state, f.Cx(), 12, f.world);
	KT1_CHECK_EQ(f.world.crosses, 1);
	f.world.units[1].pos[1] = 5; RunBlasts(f.state, f.Cx(), 13, f.world);
	KT1_CHECK_EQ(f.world.crosses, 1);                     // once per fall
	BlastUnitDestroyed(f.state, f.Cx(), {1, GIANTAIR, 0, NONE, false, true}, 14, f.world);
	KT1_CHECK(!f.state.giants.Contains(1));
	KT1_CHECK_EQ(f.state.lastBlast.damage, 200.0f);
	KT1_CHECK_EQ(f.world.bounces, 0);
}

// The original's giant death scripts hit the area ahead of the unit (UAL0401 5, XRL0403 2.5, URL0402 3 elmos)
KT1_RATE_CASE("DEATH-FORWARD", "a def's spc_death_forward moves its death blast ahead along the facing; 0 leaves it on the unit") {
	const int sps = testCase.StepsPerSecond();
	Fixture f(sps);
	BlastDefSource own; own.deathBlast = "40, 1.5"; own.mobile = true; own.deathForward = 5;
	f.blasts.units[TANK] = MakeBlastDef(own, f.config, f.armour);
	KT1_CHECK_EQ(f.blasts.units[TANK].forward, 5.0f);
	f.Add(1, TANK, 0, 0);
	f.Add(2, TANK, 1, 0); f.world.units[2].pos[2] = 16;                // 11 from the moved centre, 16 from the unit (radius 1.5 x 8 = 12)
	f.Add(3, TANK, 1, 0); f.world.units[3].pos[2] = -11;              // inside only if it did not
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 100, f.world);
	RunBlasts(f.state, f.Cx(), 100 + f.params.beatSteps, f.world);
	KT1_CHECK_EQ(static_cast<int>(f.world.adds.size()), 1);
	KT1_CHECK_EQ(f.world.adds[0].unit, 2);
	KT1_CHECK_EQ(f.state.lastBlast.pos[2], 5.0f);
	f.world.adds.clear();
	BlastDefSource none; none.deathBlast = "40, 1.5"; none.mobile = true;
	f.blasts.units[TANK] = MakeBlastDef(none, f.config, f.armour);
	f.Add(4, TANK, 0, 0);
	BlastUnitDestroyed(f.state, f.Cx(), {4, TANK, 0, NONE, false, false}, 200, f.world);
	RunBlasts(f.state, f.Cx(), 200 + f.params.beatSteps, f.world);
	KT1_CHECK_EQ(f.state.lastBlast.pos[2], 0.0f);
	bool hit3 = false; for (auto& a : f.world.adds) hit3 = hit3 || a.unit == 3;
	KT1_CHECK(hit3);
}

KT1_CASE("V19-DEATH-HALF-BUILT", "a def's spc_death_built_from gives its death blast from that share built (UAL0401 and XSL0401 0.5, URL0402 and XRL0403 0.99); without it a finished unit only") {
	const auto blasts = [](float from, float built, bool removal) {
		Fixture f(10);
		BlastDefSource s; s.deathBlast = "40, 1.5"; s.mobile = true; s.deathBuiltFrom = from;
		f.blasts.units[TANK] = MakeBlastDef(s, f.config, f.armour);
		f.Add(1, TANK, 0, 0);
		f.world.units[1].progress = built; f.world.units[1].built = built >= 1;
		f.Add(2, TANK, 1, 0);
		BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, removal, false}, 100, f.world);
		RunBlasts(f.state, f.Cx(), 100 + f.params.beatSteps, f.world);
		return f.world.adds.size() == 1;
	};
	KT1_CHECK(blasts(0.5f, 0.5f, false) && !blasts(0.5f, 0.49f, false));
	KT1_CHECK(blasts(0.99f, 0.99f, false) && !blasts(0.99f, 0.98f, false));
	KT1_CHECK(blasts(1, 1, false) && !blasts(1, 0.99f, false));
	KT1_CHECK(!blasts(0.5f, 0.8f, true));                             // reclaimed, decayed or cancelled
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

KT1_CASE("BLAST-WRECKS", "a death blast damages the wrecks and props in its area once, with no armour: the bubbles that shelter units shelter them too, one that spares friends still hits them (moho/sim/CDamage.cpp:871-915)") {
	Fixture f(30);
	f.params.beatSteps = 0;
	f.world.bubbles = true;                                                     // one bubble shelters the units; the same answer goes with the wrecks
	f.blasts.units[TANK].zone.friendly = false;
	f.Add(1, TANK, 0, 5); f.Add(2, TANK, 1, 6);
	BlastUnitDestroyed(f.state, f.Cx(), {1, TANK, 0, NONE, false, false}, 100, f.world);
	KT1_CHECK(f.world.adds.empty());
	KT1_CHECK_EQ(f.world.bubblesAsked, 1);                                      // it pays once for all under it
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 1);
	if (f.world.featureHits.size() != 1) return;
	const auto h = f.world.featureHits[0];
	KT1_CHECK_EQ(h.x, 5.0f); KT1_CHECK_EQ(h.radius, 12.0f); KT1_CHECK_EQ(h.amount, 40.0f); KT1_CHECK_EQ(h.wd, 77); KT1_CHECK(!h.byPosition); KT1_CHECK_EQ(h.shelter, 1);
}

KT1_CASE("BLAST-WRECKS-NUCLEAR", "a two-zone death damages wrecks with each zone, by their position") {
	Fixture f(30);
	f.world.bubbles = true;                                                     // a nuclear death passes them
	f.Add(1, WALLS, 0, 0);
	BlastUnitDestroyed(f.state, f.Cx(), {1, WALLS, 0, NONE, false, false}, 100, f.world);
	KT1_CHECK_EQ(f.world.bubblesAsked, 0);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 2);
	if (f.world.featureHits.size() != 2) return;
	KT1_CHECK_EQ(f.world.featureHits[0].amount, 100.0f); KT1_CHECK_EQ(f.world.featureHits[0].radius, 16.0f);
	KT1_CHECK_EQ(f.world.featureHits[1].amount, 50.0f); KT1_CHECK_EQ(f.world.featureHits[1].radius, 32.0f);
	KT1_CHECK(f.world.featureHits[0].byPosition); KT1_CHECK(f.world.featureHits[1].byPosition);
	KT1_CHECK_EQ(f.world.featureHits[0].shelter, NONE); KT1_CHECK_EQ(f.world.featureHits[1].shelter, NONE);
}

KT1_CASE("BLAST-WRECKS-SPENT", "a crash a shield took whole damages no wreck") {
	Fixture f(30);
	f.Add(1, PLANE, 0, 0, 100);
	f.world.units[1].air = AirState::Flying; f.world.units[1].hp = 0;
	f.world.bubbleCentre[1] = 20; f.world.bubbleRadius = 10; f.world.shield = 1000;
	BlastUnitDamaged(f.state, f.Cx(), {1, PLANE, 0, NONE, NONE, false}, 10, f.world);
	f.world.units[1].pos[1] = 25;
	RunBlasts(f.state, f.Cx(), 11, f.world);
	KT1_CHECK_EQ(f.world.bounces, 1);
	f.world.units[1].pos[1] = 0;
	BlastUnitDestroyed(f.state, f.Cx(), {1, PLANE, 0, NONE, false, true}, 20, f.world);
	KT1_CHECK(f.world.featureHits.empty());
	KT1_CHECK_EQ(static_cast<int>(f.world.scorched.size()), 1);                 // it did come down
}
