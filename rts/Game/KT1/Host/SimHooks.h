/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the one way a system hears an engine event inside the call, before any Lua gadget does. For a rule whose
// result must be there before the engine goes on: damage dealt inside an explosion, a projectile's record dropped before
// its id is used again, a dead unit's ground freed. Everything that can wait for the step's end takes the batched events
// instead (Phases::Add with an event mask).
//
// A system registers at game setup (LoadConfig), under its registered name:
//   KT1::SimHooks::AddExplosion("Damage", 0, [this](int weaponDefID, const WeaponDef* wd, const CExplosionParams& p) {...});
// Whether its listeners are in check mode is the system's switch. Order within an event: (order, system name). Every
// listener hears every event; none can stop another or Lua.
//
// Check mode: the listener runs and writes nothing (Check::MayWrite is false inside it), and its claim is ignored.
// Writes in a listener go through Check::MayWrite, as everywhere; sounds, effects and log lines through DisplayEvents
// (the call is inside the sim: nothing here touches a drawer or the sound system).
// Intel's fake units (Fakes.h): a fake's unit call-ins (destroyed, damaged, given) reach only systems with
// RuleInfo.seesFakes; explosions and projectiles reach every listener, as the batched events do.
//
// A listener may cause further events (splash damage that kills): their listeners run nested, inside this one.

#ifndef KT1_HOST_SIM_HOOKS_H
#define KT1_HOST_SIM_HOOKS_H

#include <functional>

class CProjectile;
class CUnit;
struct CExplosionParams;
struct WeaponDef;

namespace KT1 {

// Snapshot at impact; a listener may change or remove the unit before later listeners run.
struct RamImpactEvent {
	int unitID;
	int frame;
	float x, y, z;
};

class SimHooks {
public:
	// weaponDef is null for debris (weaponDefID under 0). True: the explosion's effects are claimed (no engine graphics).
	using ExplosionFn = std::function<bool(int weaponDefID, const WeaponDef* weaponDef, const CExplosionParams& params)>;
	using ProjectileFn = std::function<void(const CProjectile* projectile)>;   // synced projectiles only
	using UnitDeletedFn = std::function<void(int unitID)>;   // final removal, before ID reuse
	using UnitDestroyedFn = std::function<void(const CUnit* unit, const CUnit* attacker, int weaponDefID)>;
	// after the damage is applied; paralyzer: a stun weapon's hit
	using UnitDamagedFn = std::function<void(const CUnit* unit, const CUnit* attacker, float damage, int weaponDefID, int projectileID, bool paralyzer)>;
	using UnitGivenFn = std::function<void(const CUnit* unit, int oldTeam, int newTeam)>;   // the unit is the new army's

	using RamImpactFn = std::function<void(const RamImpactEvent&)>;

	static void AddExplosion(const char* system, int order, ExplosionFn fn);
	static void AddProjectileCreated(const char* system, int order, ProjectileFn fn);
	static void AddProjectileDestroyed(const char* system, int order, ProjectileFn fn);
	static void AddUnitDeleted(const char* system, int order, UnitDeletedFn fn);
	static void AddUnitDestroyed(const char* system, int order, UnitDestroyedFn fn);
	static void AddUnitDamaged(const char* system, int order, UnitDamagedFn fn);
	static void AddUnitGiven(const char* system, int order, UnitGivenFn fn);
	static void AddRamImpact(const char* system, int order, RamImpactFn fn);
	static void Reset();   // game shutdown
};

namespace SimHookCalls {
// raised by the engine's explosion (System/EventHandler.h), and by a rule whose impact is not an engine projectile: then the
// listeners here hear it, and no engine client does (no second effect, sound or damage)
bool Explosion(int weaponDefID, const WeaponDef* weaponDef, const CExplosionParams& params);
void RamImpact(const RamImpactEvent& impact, bool fake);
}

} // namespace KT1

#endif
