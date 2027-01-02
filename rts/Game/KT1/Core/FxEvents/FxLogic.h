/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the synced effect logic as free functions (replaces fx_core, fx_build_sets, fx_death_sets,
// fx_script_relay, fx_events and the synced halves of gfx_scorch, fx_blasts, gfx_criteria_fx, gfx_fog_death_puff and
// fx_depth). Wreck physics: FxWreck.h. The missile relay: FxStrategic.h. No engine include.
//
// Look only: nothing here changes the game except the wrecks' places and the unit wreck's draw flag.

#ifndef KT1_FX_LOGIC_H
#define KT1_FX_LOGIC_H

#include <cstdint>

#include "Game/KT1/Core/FxEvents/FxState.h"
#include "Game/KT1/Core/Projectiles/EndKind.h"

namespace KT1::Core::Fx {

struct FxEnv {                          // what every call needs
	const FxEventsConfig& config;
	const FxDefs& defs;
	const WorldQuery& world;
	FxState& state;
	FxOutput& out;
	int32_t step = 0;
};

struct FxCapacity { int32_t units = 0, features = 0, weaponDefs = 0; };

// after Rate is set and defs are built; scale: the mod option fx_scale, else config.core.scale
void InitFx(FxState& s, const FxEventsConfig& config, const FxCapacity& capacity, float scale);
void StartStep(const FxEnv& env);       // the budget's step, the per step limits, the Scale event

// the effect budget (GG.Fx.Spawn): false when pooled, unknown or refused
bool Spawn(const FxEnv& env, const EffectRef& effect, const Vec3& pos, const Vec3& dir, Priority priority, float length = 0.0f,
	Projectiles::HitEnd end = Projectiles::HitEnd(), bool capped = true);
bool Intercept(const FxEnv& env, const Vec3& pos, const Vec3* from);     // GG.Fx.Intercept

// sim events, in the order raised
struct ExplosionIn {
	int32_t weaponDef = -1, owner = -1;
	Vec3 pos;
	bool onGroundUnit = false;    // it hit a unit standing on land
	int32_t shot = -1;            // the projectile, when it struck a unit or feature at pos
	Projectiles::HitEnd end;      // what it struck and why it ended, for the hit set
	Vec3 dir;                     // the shot's flight at the hit, any length; 0, 0, 0: not told
};
// Which way a hit throws, length 1 (weapons with fx_hit_throw 1; look only). The ground: on along the surface for a flat shot, off the
// surface for a steep one, never into it. Water, and a burst in the air: the same over a level surface. Armour: back towards the shooter,
// lifted. A flight not told: straight up.
Vec3 ThrowDir(const FxEnv& env, const ExplosionIn& in);
// hit set, own and gated marks, depth hit, script tree, scorch request, blast core and blast, wreck push, Impact
void OnExplosion(const FxEnv& env, const ExplosionIn& in);
// A shield stopped the shot or the beam's pulse, without an explosion: the weapon's own shield set, at the rate of its hit; none: nothing.
// PARITY:lua Projectile.OnImpact, CollisionBeam.OnImpact 'Shield' (faf-re EImpactTypeTypeInfo.cpp IMPACT_Shield): FxImpactShield alone,
// and at a beam's end its end point too.
struct ShieldStruckIn { int32_t weaponDef = -1, owner = -1; Vec3 pos, dir; };   // dir: the flight, any length; 0, 0, 0: not told
void OnShieldStruck(const FxEnv& env, const ShieldStruckIn& in);
void OnShotRemoved(const FxEnv& env, int32_t weaponDef, const Vec3& pos);   // shot down without an explosion: the hit set's layers for that alone

struct UnitHitIn { int32_t unit = -1, attacker = -1, weaponDef = -1; float damage = 0.0f; bool inAir = false; };   // inAir: the unit flies
void OnUnitDamaged(const FxEnv& env, const UnitHitIn& in);               // confirmation; damage-state tracking

struct UnitGoneIn { int32_t unit = -1; UnitNow now; bool setsLater = false, quiet = false; };   // now: read while the unit exists; setsLater: OnDeathSets follows; quiet: removed, not killed
void ForgetBeamEffects(const FxEnv& env, int32_t unit);
void OnUnitDestroyed(const FxEnv& env, const UnitGoneIn& in);            // death sets, Death, FogDeath, CritDeath, giant ring
void OnDeathSets(const FxEnv& env, const UnitGoneIn& in);                // the death sets alone (fx_death_sets' place)
void OnUnitCreated(const FxEnv& env, int32_t unit, int32_t defId, float build);
void OnUnitFinished(const FxEnv& env, int32_t unit);

struct ProjectileIn {
	int32_t projectile = -1, weaponDef = -1, owner = -1;
	Vec3 pos, vel;
	bool quiet = false;   // gone without an impact
	Projectiles::EndCause cause = Projectiles::EndCause::Unknown;
};
void OnProjectileCreated(const FxEnv& env, const ProjectileIn& in);      // ShotStart, DepthLaunch
void OnProjectileDestroyed(const FxEnv& env, const ProjectileIn& in);    // ShotEnd, at the place it struck a unit or feature this step, else at in.pos
void OnFeatureCreated(const FxEnv& env, int32_t feature, int32_t defId, const Vec3& pos);   // hides a unit wreck
void OnFeatureDestroyed(const FxEnv& env, int32_t feature);

// The step's work, in parts that a caller may run at the places of the gadgets they replace: fx_build_sets, then
// fx_death_sets (due sets, damage states), then fx_wreck_physics
enum class FxPart : uint8_t { Build, Deaths, Wrecks };
constexpr uint32_t PartBit(FxPart part) { return 1u << static_cast<uint32_t>(part); }
void StepPart(const FxEnv& env, FxPart part);
// the step: the build, death and damage-state sets, wrecks to show again, wrecks in motion; later: PartBit of the parts
// the caller runs itself with StepPart
void StepFx(const FxEnv& env, uint32_t later = 0);

// a classified blast from a rule (GG.CombatFx.Forward); false: over the step's limit
bool ForwardBlast(const FxEnv& env, BlastClass cls, BlastFamily family, Faction faction, const Vec3& pos, int32_t weaponDef);

// abilities (GG.FxEvents); false: over the step's limit
bool RelayTeleport(const FxEnv& env, Teleport event);                    // y and seen are filled here
bool RelayTeleportPad(const FxEnv& env, TeleportPad event);              // y is filled here; not counted in the step's limit
bool RelayCrash(const FxEnv& env, int32_t unit);
bool RelayRemnant(const FxEnv& env, int32_t unit, const Vec3& pos);
bool RelayRemnantBeam(const FxEnv& env, int32_t unit, const Vec3& from, const Vec3& to);
bool RelaySacrifice(const FxEnv& env, Sacrifice event);                  // sizes and seen are filled here

} // namespace KT1::Core::Fx

#endif
