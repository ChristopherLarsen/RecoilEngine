/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: the state and the decisions of cmb_damage.lua and cmb_impact_patterns.lua (LUA-FREE H01, step S21).
// No engine include: the adapter (Rules/Damage) implements World, tests give their own. death_blast.lua: BlastState.h.
//
// REQ CMB-006, CMB-008, CMB-022. The UnitPreDamaged order is the gadgets' layer order: DamageRules (layer -10), then
// PatternRules (layer -9) on its answer. The pulses and splits run after the move, in the order RunDotPulses, RunSplits,
// RunPatternPulses. AddDamage re-enters the chain from inside a run: a porter walks the pulse lists by index, and the
// state's in* marks say which run is on, as the Lua's do.
// The adapter hears Explosion, ProjectileCreated, ProjectileDestroyed and UnitDestroyed synchronously (the Lua acts
// inside the call-in: an event batch is too late). A dying unit stops colliding with shots (CMB-008 R5): the adapter
// calls World::ClearBlocking from UnitDestroyed.
// Columns (check, trace, replay): hit_result and rule_hit = lastHit, dot_entries = dots and stages, last_kill = lastKill.

#ifndef KT1_CORE_DAMAGE_STATE_H
#define KT1_CORE_DAMAGE_STATE_H

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DenseIndex.h"
#include "Game/KT1/Core/Damage/CombatEvents.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageTypes.h"

namespace KT1::Core::Damage {

// cluster munitions (07-061): a parent projectile that bursts into children
// 07-019 (WVFX-CLS-001): Water and Time split the parent mid-flight (RunSplits); Rows gives child k its own ranges
enum class ClusterTrigger : uint8_t { None, Impact, Water, Time, Killed };
enum class ClusterVelMode : uint8_t { Inherit, Scatter, Rows };

// per weapon def, made at Start from def data
struct WeaponRules {
	bool rules = false;            // customParams.scan_interval: cmb_damage's rules apply
	bool friendlyFire = true;      // customParams.friendly_fire; PARITY:D20 the original defaults DamageFriendly to true
	bool selfDamage = false;       // customParams.self_damage
	bool patternDot = false;       // incendiary: the pulses are the pattern's, not cmb_damage's
	bool split = false;            // split_on_water with a split_count
	bool splitDecaying = false;    // customParams.split_weave is "decaying"
	bool hasHitEffect = false;     // customParams.fx_hit (the second stage's look)
	Pattern pattern = Pattern::None;
	float damage = 0;              // damages[0]
	float patternDamage = 0;       // damages.default or damages[0] or customParams.damage
	float initial = 0;             // customParams.initial_damage
	float dotTime = 0;             // seconds
	float dotPulses = 0;
	float aoe = 0;                 // damageAreaOfEffect or areaOfEffect, as the Lua value
	float radius = 0;              // aoe (already a radius): the area test and pulses, and the pattern's pulses
	float splashRadiusMu = 0;      // > 0: the first weapon of a splash unit (aoe / elmos_per_mu)
	int32_t splitCount = 0;
	int32_t clusterChildWeapon = NONE;      // customParams.cluster_child_weapon by id; NONE: disabled
	int32_t clusterCount = 0;               // customParams.cluster_count (also cluster_visual's visual children)
	ClusterTrigger clusterTrigger = ClusterTrigger::None;   // customParams.cluster_trigger
	float clusterDamageShare = -1;          // customParams.cluster_damage_share; below 0: the child's own
	ClusterVelMode clusterVelMode = ClusterVelMode::Inherit;   // customParams.cluster_vel_mode
	float clusterVyMin = 1.04f, clusterVyMax = 3.12f;        // customParams.cluster_vy_min / _max (07-061 defaults)
	float clusterVhMin = 1.56f, clusterVhMax = 4.16f;        // customParams.cluster_vh_min / _max
	std::vector<float> clusterVelRows;      // customParams.cluster_vel_rows: 6 per child (x, y, z min/max), data units
	float clusterVelScale = 1;              // customParams.cluster_vel_scale: data units to elmos per frame
	float clusterTimeS = -1;                // customParams.cluster_time_s: Time trigger, seconds after launch
	float childWeaveMu = 0;        // customParams.split_child_weave
	float childWeaveFrequency = 0;
	float selfDestructS = -1;      // below 0: none
	int32_t fragCount = 0;         // burst_fragments, first fragmentation (customParams.frag_count)
	float fragHeightMu = 0;        // customParams.frag_height_mu; split below this height above the surface
	float fragRadiusMu = 0;        // customParams.frag_radius_mu; how far beside the shell's own place the children come down
	float fragChildSpeed = 0;      // customParams.frag_child_speed, MU/s
	int32_t frag2Count = 0;        // a second fragmentation of the first children, if any (frag2_*)
	float frag2HeightMu = 0;
	float frag2RadiusMu = 0;
	float frag2ChildSpeed = 0;     // MU/s
	float fragSpeedRangeMu = 3;    // PARITY:projectiles, customParams.frag_speed_range: a piece's speed is up to this much off, MU/s
	float fragSideMu = 0;          // customParams.frag_side_speed, MU/s: above 0 a light shell's split (SplitAcross), once
	bool fragCentre = true;        // customParams.frag_centre: its first piece keeps the shell's way
	float fragAngleStep = 0;       // customParams.frag_angle_step, radians between its side pieces; 0: evenly round
	float fragAngleVary = 0;       // customParams.frag_angle_vary: a side piece is up to this share of a step off
	float fragSightMu = 0;         // customParams.frag_sight_r: the sight its split leaves to the shell's army
	float fragSightS = 0;          // customParams.frag_sight_s, seconds
};

// per unit def
struct UnitRules {
	bool damageable = true;        // customParams.cmb_damageable is not "0"
	bool profiled = false;         // the def has an economy profile (customParams.eco_code)
	int32_t armourClass = 0;       // ArmourTable::ClassIndex of cmb_armour_class, armour_profile or the default
	uint8_t kind = 0;              // KindBit
};

struct DamageDefs {
	std::vector<WeaponRules> weapons;   // by weapon def id
	std::vector<UnitRules> units;       // by unit def id
	// nullptr: an engine damage source or an unknown id
	const WeaponRules* Weapon(int32_t id) const {
		return (id >= 0 && static_cast<size_t>(id) < weapons.size()) ? &weapons[id] : nullptr;
	}
	const UnitRules* Unit(int32_t id) const {
		return (id >= 0 && static_cast<size_t>(id) < units.size()) ? &units[id] : nullptr;
	}
};

// the config in sim units, made at setup and again after a fixture overlay
struct DamageParams {
	float deathThreshold = 0;
	float wallSpill = 0;
	float elmosPerMu = 0;
	int32_t stepsPerSecond = 1;        // pulse times: step + floor(seconds * stepsPerSecond + 0.5)
	float twoStageFirst = -1;          // below 0: unset
	float twoStageSecond = -1;
	float twoStageDelayS = -1;
	float weaveHoldS = 0, weaveStartMu = 0, weaveStepS = 0, weaveEndMu = 0, weaveEndFrequency = 0;
	float weaveFrequencyPerAmplitude = 0, weaveMinFrequency = 0;
	std::vector<float> weaveStepsMu;
};

DamageParams MakeParams(const DamageConfig& config, int32_t stepsPerSecond);

// customParams-class and damage-type multipliers (CMB-007); also read by shields and the death blast
class ArmourTable {
public:
	void Build(const DamageConfig& config);
	int32_t ClassIndex(std::string_view name) const;   // no name: the default class; a name the table lacks: NONE, every type counts 1
	int32_t TypeIndex(std::string_view type) const;    // an empty type: the default type; NONE: no class lists it
	float Mult(int32_t classIndex, int32_t typeIndex) const;   // REQ CMB-007 R2, R3: unlisted counts 1

private:
	std::vector<std::string> classes, types;
	std::vector<float> mults;                          // classes x types
	int32_t fallbackClass = NONE, fallbackType = NONE;
};

// REQ CMB-007: DamageApi.h ArmourMult, a unit def's armour class against a damage type (nullptr or "": the default
// type). An unknown def counts 1.
float UnitDefArmourMult(const ArmourTable& table, const DamageDefs& defs, int32_t unitDef, const char* damageType);

// what a projectile is aimed at, as the engine reports it
struct ProjectileAim {
	bool present = false;
	bool ground = false;           // pos is the target; else id
	int32_t type = 0;              // the engine's target type, handed back unchanged
	int32_t id = NONE;
	float pos[3] = {};
};

// the engine and the other families' rules, as the damage system reads and writes them. Writes go through
// SimContext::Write in the adapter. Unit lists come in the order the Lua's query gave them, intel's fakes left out.
class World {
public:
	virtual ~World() = default;
	virtual bool ValidUnit(int32_t unit) = 0;                       // Spring.ValidUnitID
	virtual bool DeadUnit(int32_t unit) = 0;                        // Spring.GetUnitIsDead
	virtual int32_t UnitTeam(int32_t unit) = 0;                     // NONE: gone
	virtual bool Allied(int32_t teamA, int32_t teamB) = 0;
	virtual bool Truce(int32_t attackerTeam, int32_t team) = 0;     // GG.Options.Truce; false with no truce
	virtual bool Health(int32_t unit, float& health, float& maxHealth) = 0;
	virtual bool Position(int32_t unit, float (&pos)[3]) = 0;
	virtual void UnitsInSphere(const float (&pos)[3], float radius, std::vector<int32_t>& out) = 0;
	virtual void UnitsInCylinder(float x, float z, float radius, std::vector<int32_t>& out) = 0;
	// CMB-006 v5 R2: the units an area pulse at pos reaches, by the first hit's own test (the engine: its collision-volume
	// distance); here: within the radius across, not farther than it above or below
	virtual void UnitsInBlast(const float (&pos)[3], float radius, std::vector<int32_t>& out) {
		UnitsInCylinder(pos[0], pos[2], radius, out);
		std::erase_if(out, [&](int32_t v) {
			float q[3] = {};
			return !Position(v, q) || std::fabs(q[1] - pos[1]) > radius;
		});
	}
	virtual void AddDamage(int32_t unit, float amount, int32_t attacker, int32_t weaponDef) = 0;   // Spring.AddUnitDamage
	virtual int32_t UnitDefOf(int32_t) { return NONE; }             // NONE: gone
	virtual void WallsBeside(int32_t, std::vector<int32_t>&) {}     // walls whose footprint shares a side with this unit's
	virtual void ClearBlocking(int32_t unit) = 0;                   // SetUnitBlocking(unit, false, false, false)
	virtual void Show(const DotTick& tick) = 0;
	// CMB-006 v5 R6, CMB-022 v4 R3, R4: a pulse or a later stage is an area hit of its own for the bubbles (CMB-010 R4, R8):
	// called before its damage, which the shields then shelter by it
	virtual void FollowUpShield(int32_t, const float (&)[3], float, float, int32_t) {}
	virtual void HitEffect(int32_t weaponDef, const float (&pos)[3], Projectiles::HitEnd end) = 0;   // the second stage's look (GG.Fx.Spawn)
	// PARITY: TIFFragmentationSensorShell01_script.lua OnImpact: two emitters where the shell bursts (customParams.fx_split); no effect without it
	virtual void SplitEffect(int32_t, const float (&)[3]) {}
	// a piece the split made, for its own look; nothing of the rules reads it
	virtual void SplitPiece(int32_t) {}
	// split torpedoes
	virtual bool ProjectilePosition(int32_t projectile, float (&pos)[3]) = 0;     // false: gone
	virtual void ProjectileVelocity(int32_t projectile, float (&velocity)[3]) = 0;
	virtual ProjectileAim Aim(int32_t projectile) = 0;
	virtual ProjectileAim GroundAim(int32_t projectile) { return Aim(projectile); }   // the place it flies to now, as a ground point
	// Spring.SpawnProjectile with the parent's weapon, place, velocity, owner and team; NONE: refused
	virtual int32_t SpawnChild(int32_t weaponDef, const float (&pos)[3], const float (&velocity)[3], int32_t owner, int32_t team) = 0;
	virtual void SetAim(int32_t projectile, const ProjectileAim& aim) = 0;   // the engine target and the flight's (projectiles)
	// a piece of a shell flies free: this velocity (elmos a step) and this fall (elmos a step, each step), not its weapon's launch
	virtual void FlyFree(int32_t, const float (&)[3], float) {}
	virtual int32_t ProjectileTeam(int32_t) { return NONE; }        // the shell's own, its shooter may be dead
	virtual void LeaveSight(int32_t, float, float, float, float) {}  // team, x, z (elmos), radius (map units), seconds
	// the guided flight's weave (GG.CmbProjectiles.flights: zig in elmos, redraw every n steps); false: no flight
	virtual bool SetWeave(int32_t projectile, float amplitude, int32_t everySteps) = 0;
	virtual void DeleteProjectile(int32_t projectile) = 0;
	virtual void BurstProjectile(int32_t projectile) = 0;           // Spring.SetProjectileCollision
	virtual float GroundHeight(float, float) { return 0; }          // elmos; BlastWorld makes it abstract again
	virtual float Random() { return 0.5f; }                         // 0..1: a cluster child's velocity draw
};

// what one shot has already done (REQ CMB-006 R5, R6): cmb_damage's firstHit and dotDone
struct ShotMemory {
	int32_t projectile = NONE;
	bool first = false;                 // a point hit: the initial damage was counted
	bool dot = false;                   // an area shot's pulses were scheduled
	std::vector<int32_t> hit;           // an area shot: the units that had the initial damage
	bool impact = false;                // an area shot with pulses: where it exploded (CMB-006 v5 R6: the pulses' centre)
	float at[3] = {};
};

// a split torpedo before and after it enters the water; for a fragment shell, its fragmentation stage
struct SplitParent {
	int32_t projectile = NONE;
	int32_t weaponDef = NONE;
	int32_t owner = NONE;
	int32_t stage = 0;             // fragment shells: 0 first fragmentation, 1 the second (terminals untracked)
	int32_t seenStep = -1;         // the first RunSplits step that saw it (the Time trigger's clock)
};

struct SplitChild {
	int32_t projectile = NONE;
	int32_t weaponDef = NONE;
	int32_t bornStep = 0;
	float share = -1;   // a cluster child's fraction of a hit (0: visual); below 0: 1 / splitCount, or its own
};

struct DamageState {
	void Init(int32_t maxUnits);

	// Death observers can read the old result until another unit takes its id.
	void UnitCreated(int32_t unit);
	DenseIndex hurt;
	Column<HitResult> lastHit;          // columns hit_result, rule_hit
	Column<KillRecord> lastKill;        // column last_kill
	std::vector<ShotMemory> shots;      // ascending projectile id
	std::vector<DotPulse> dots;         // schedule order
	std::vector<PatternPulse> stages;   // schedule order
	std::vector<SplitParent> parents;   // ascending projectile id
	std::vector<SplitChild> children;   // ascending projectile id
	bool inDot = false;                 // RunDotPulses is giving damage
	bool inSplash = false;              // SplashExplosion is giving damage
	bool inStage = false;               // RunPatternPulses is giving damage
	bool inSpill = false;               // a wall is passing a hit on: no further pass (not saved: never set between steps)
	int32_t splits = 0;                 // torpedoes that split (GG.CmbPatterns.splits)
};

// UnitPreDamaged, cmb_damage's rules
HitResult DamageRules(DamageState& state, const DamageDefs& defs, const DamageParams& params, const Hit& hit, int32_t step, World& world);
// UnitPreDamaged, cmb_impact_patterns' rules on that answer; records the final hit and any lethal result
HitResult PatternRules(DamageState& state, const DamageDefs& defs, const DamageParams& params, const Hit& hit, const HitResult& in, World& world);

// Explosion, cmb_damage: the full hit to every unit in a splash weapon's radius (edge inside); returns the units hit
int32_t SplashExplosion(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, World& world);
// Explosion, cmb_impact_patterns (and GG.CmbPatterns.Impact): schedules a pattern's pulses; false: no pattern
bool PatternImpact(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, int32_t step, Projectiles::HitEnd end = Projectiles::HitEnd());
// Explosion, a cluster bomb's first impact: the visual children once (its parent entry is the guard); no SetAim/Delete
void ClusterExplosion(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, const float (&pos)[3],
	int32_t attacker, int32_t projectile, World& world, Projectiles::HitEnd end = Projectiles::HitEnd());

void ProjectileCreated(DamageState& state, const DamageDefs& defs, int32_t projectile, int32_t owner, int32_t weaponDef);
// check mode: a child the Lua spawned (its own split), so the child's share and weave are worked out as RunSplits would
void AdoptChild(DamageState& state, int32_t projectile, int32_t weaponDef, int32_t step);
void ProjectileDestroyed(DamageState& state, int32_t projectile);
// a light shell that strikes something before its height splits there too; the strike itself is one of its pieces
void FragmentImpact(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t projectile, const float (&pos)[3], World& world);
// Explosion, a cluster parent's impact: the parent is consumed once, even on an air hit (no children then)
void ClusterImpact(DamageState& state, const DamageDefs& defs, int32_t projectile, const float (&pos)[3], bool airHit, int32_t step, World& world);
// DS-000222: a missile shot down by a defence splits where it is (trigger Killed); the caller then deletes it. False: it does not split
bool ClusterKilled(DamageState& state, const DamageDefs& defs, int32_t projectile, const float (&pos)[3], int32_t step, World& world);
// Explosion: where an area shot with pulses exploded (before its damage)
// CMB-010 R8 with CMB-006 R5 and CMB-022 R4: the amount an area hit carries at impact (what a bubble absorbs from), from the
// engine's damage: the initial damage added, the first stage's share of a two-stage weapon
float FirstHitAmount(const DamageDefs& defs, const DamageParams& params, int32_t weaponDef, float engineDamage);
void ExplosionAt(DamageState& state, const DamageDefs& defs, int32_t weaponDef, int32_t projectile, const float (&pos)[3]);

void RunDotPulses(DamageState& state, const DamageDefs& defs, int32_t step, World& world);
void RunSplits(DamageState& state, const DamageDefs& defs, const DamageParams& params, int32_t step, World& world);
void RunPatternPulses(DamageState& state, const DamageDefs& defs, int32_t step, World& world);

// cmb_drop.lua D.SplitWeave: amplitude (map units) and redraws a second, `age` seconds after the split (REQ CMB-022 R5)
void SplitWeave(const DamageParams& params, const WeaponRules& weapon, float age, float& amplitudeMu, float& frequency);

} // namespace KT1::Core::Damage

#endif
