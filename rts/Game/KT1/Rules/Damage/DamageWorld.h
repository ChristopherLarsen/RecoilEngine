/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Damage: the engine World the Core calls and the synced Lua hooks, split from KT1Damage.cpp (the file-size
// limit). Included by KT1Damage.cpp only.

#ifndef KT1_RULES_DAMAGE_WORLD_H
#define KT1_RULES_DAMAGE_WORLD_H

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/PlasmaRepulser.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace KT1::DamageWorldImpl {

using namespace Core::Damage;

constexpr const char* NAME = "Damage";
constexpr const char* TRUCE_OPTION = "truce";       // game_options.lua: O.Number("truce", 0), seconds (truce, else opt_truce)

// Lua's tonumber on a custom param; `fallback` when absent or not a number
inline float Number(const spring::unordered_map<std::string, std::string>& cp, const char* key, float fallback, bool* found = nullptr) {
	const auto it = cp.find(key);
	if (found) *found = false;
	if (it == cp.end()) return fallback;
	const char* s = it->second.c_str();
	char* end = nullptr;
	const float v = std::strtof(s, &end);
	if (end == s) return fallback;
	while (*end == ' ' || *end == '\t') ++end;
	if (*end != '\0') return fallback;
	if (found) *found = true;
	return v;
}

inline const std::string* Param(const spring::unordered_map<std::string, std::string>& cp, const char* key) {
	const auto it = cp.find(key);
	return it == cp.end() ? nullptr : &it->second;
}

// the synced Lua functions the rules that are still Lua give the damage system (GG.CmbProjectiles, GG.Fx; death_blast's
// bridge: GG.RemoveWithoutBlast, GG.CargoDeath, GG.Shields, GG.Vet, GG.FxEvents, GG.CombatFx). A ref is dropped, never
// unref'd: the state may be gone, or a new one at its address (a few registry slots a load).
struct LuaHooks {
	lua_State* L = nullptr;
	int flightAim = LUA_NOREF, flightWeave = LUA_NOREF, hitEffect = LUA_NOREF, dotTick = LUA_NOREF;
	int noBlast = LUA_NOREF, cargoNoBlast = LUA_NOREF, cargoFall = LUA_NOREF, shieldBlast = LUA_NOREF, shelter = LUA_NOREF;
	int credit = LUA_NOREF, crashTrail = LUA_NOREF, crashBurst = LUA_NOREF, scorch = LUA_NOREF, blastLog = LUA_NOREF;

	// pushes the function; false (nothing pushed) when it is absent
	bool Push(int ref) const {
		if (L == nullptr || ref == LUA_NOREF) return false;
		lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
		return true;
	}
	// calls the pushed function with n arguments; the first result as a boolean
	bool Call(int n, const char* what) const {
		if (lua_pcall(L, n, 1, 0) != 0) {
			LOG_L(L_ERROR, "[KT1] Damage: hook %s failed: %s", what, lua_tostring(L, -1));
			lua_pop(L, 1);
			return false;
		}
		const bool r = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return r;
	}
	// as Call; the first result as a number, `fallback` when it is not one
	float CallNumber(int n, const char* what, float fallback) const {
		if (lua_pcall(L, n, 1, 0) != 0) {
			LOG_L(L_ERROR, "[KT1] Damage: hook %s failed: %s", what, lua_tostring(L, -1));
			lua_pop(L, 1);
			return fallback;
		}
		const float r = lua_isnumber(L, -1) ? lua_tofloat(L, -1) : fallback;
		lua_pop(L, 1);
		return r;
	}
};

// the hooks' refs in the order a saved game keeps them (Core/Damage/DamageSave.h AdapterSave::hooks)
inline constexpr int LuaHooks::* HOOK_ORDER[] = {&LuaHooks::flightAim, &LuaHooks::flightWeave, &LuaHooks::hitEffect,
	&LuaHooks::dotTick, &LuaHooks::noBlast, &LuaHooks::cargoNoBlast, &LuaHooks::cargoFall, &LuaHooks::shieldBlast,
	&LuaHooks::shelter, &LuaHooks::credit, &LuaHooks::crashTrail, &LuaHooks::crashBurst, &LuaHooks::scorch, &LuaHooks::blastLog};


inline void UnitsExact(const float3& mins, const float3& maxs, std::vector<CUnit*>& out) {
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, mins, maxs);
	out.assign(q.units->begin(), q.units->end());
}

class EngineWorld final : public BlastWorld {
public:
	LuaHooks hooks;
	int32_t blastWeaponDef = NONE;               // the blast weapon: its hits carry the check input (shelter)
	float burstLift = 0;                         // elmos the crash burst is raised (look only)
	std::vector<std::string> blastType;          // by unit def: the damage type its blast names, for the shields
	std::map<int32_t, int32_t> deadDef;          // unit -> its def at death, for a blast that goes off after it
	bool luaLog = false;                         // the blastLog hook asked (GG.SpcExp.keepLog)
	const Core::SortedIdList* falling = nullptr; // the units falling: a contact blast's unit is alive and its own
	bool check = false;
	float truceUntil = 0;                        // frames: game_options' truceUntil
	int32_t asked = 0;                           // children asked for since the last parent was removed (check: split)
	std::map<std::pair<int32_t, int32_t>, int32_t> seq;   // (unit, weapon def) -> AddDamage calls this step
	int32_t seqFrame = -1;

	static CUnit* U(int32_t id) { return id >= 0 ? unitHandler.GetUnit(id) : nullptr; }
	static CProjectile* P(int32_t id) { return id >= 0 ? projectileHandler.GetProjectileBySyncedID(id) : nullptr; }

	bool ValidUnit(int32_t unit) override { return U(unit) != nullptr; }
	bool DeadUnit(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr && u->isDead; }
	int32_t UnitTeam(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr ? u->team : NONE; }
	bool Allied(int32_t a, int32_t b) override { return teamHandler.AlliedTeams(a, b); }
	// GG.Options.Truce: attackerTeam and team and frame < truceUntil and not allied
	bool Truce(int32_t attackerTeam, int32_t team) override {
		return attackerTeam != NONE && team != NONE && static_cast<float>(gs->frameNum) < truceUntil && !teamHandler.AlliedTeams(attackerTeam, team);
	}
	bool Health(int32_t unit, float& health, float& maxHealth) override {
		const CUnit* u = U(unit);
		if (u == nullptr) return false;
		health = u->health;
		maxHealth = u->maxHealth;
		return true;
	}
	bool Position(int32_t unit, float (&pos)[3]) override {
		const CUnit* u = U(unit);
		if (u == nullptr) return false;
		pos[0] = u->pos.x; pos[1] = u->pos.y; pos[2] = u->pos.z;
		return true;
	}
	// Spring.GetUnitsInSphere: the quad field's units in the box, by mid position; intel's fakes left out
	void UnitsInSphere(const float (&p)[3], float radius, std::vector<int32_t>& out) override {
		const float3 c(p[0], p[1], p[2]);
		const float r2 = radius * radius;
		UnitsExact(float3(p[0] - radius, 0.0f, p[2] - radius), float3(p[0] + radius, 0.0f, p[2] + radius), scratch);
		for (const CUnit* u : scratch)
			if (!Fakes::Is(u) && u->midPos.SqDistance(c) <= r2) out.push_back(u->id);
	}
	void UnitsInCylinder(float x, float z, float radius, std::vector<int32_t>& out) override {
		const float r2 = radius * radius;
		UnitsExact(float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius), scratch);
		for (const CUnit* u : scratch)
			if (!Fakes::Is(u) && u->midPos.SqDistance2D(float3(x, 0.0f, z)) <= r2) out.push_back(u->id);
	}
	// Spring.AddUnitDamage(unit, amount, 0, attacker, weaponDef)
	void AddDamage(int32_t unit, float amount, int32_t attacker, int32_t weaponDef) override {
		if (check) {
			if (seqFrame != gs->frameNum) { seq.clear(); seqFrame = gs->frameNum; }
			const int32_t n = seq[{unit, weaponDef}]++;
			if (weaponDef != NONE && weaponDef == blastWeaponDef) {
				Check::Value v;
				v.v[0] = amount;
				v.hasInput = true;                       // input 0: no shelter asked (see the header)
				Check::Native(NAME, "AddDamage", unit, weaponDef, n, v);
			} else {
				Check::Native(NAME, "AddDamage", unit, weaponDef, n, amount);
			}
		}
		if (!Check::MayWrite()) return;
		CUnit* u = U(unit);
		if (u == nullptr) return;
		DamageArray damages;
		damages.Set(u->armorType, amount);
		u->DoDamage(damages, ZeroVector, U(attacker), weaponDef, -1);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
	}
	// Spring.SetUnitBlocking(unit, false, false, false)
	void ClearBlocking(int32_t unit) override {
		if (!Check::MayWrite()) return;
		CUnit* u = U(unit);
		if (u == nullptr) return;
		u->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		u->UnBlock();
		u->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
	}
	// the event, and the glue's dotTick hook: SendToUnsynced("dot_tick", unit or -1, x, y, z, radius) for gfx_unit_fx, as the
	// gadgets sent it, until UnitFx draws the event (its OnDotTick is a stub; S21 flip review 2026-11-29)
	void Show(const DotTick& tick) override {
		DisplayEvents::Send(tick);
		if (!Check::MayWrite() || !hooks.Push(hooks.dotTick)) return;
		lua_pushnumber(hooks.L, tick.unit);
		lua_pushnumber(hooks.L, tick.pos[0]); lua_pushnumber(hooks.L, tick.pos[1]); lua_pushnumber(hooks.L, tick.pos[2]);
		lua_pushnumber(hooks.L, tick.radius);
		hooks.Call(5, "dotTick");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	void HitEffect(int32_t weaponDef, const float (&pos)[3]) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.hitEffect)) return;
		lua_pushnumber(hooks.L, weaponDef);
		lua_pushnumber(hooks.L, pos[0]); lua_pushnumber(hooks.L, pos[1]); lua_pushnumber(hooks.L, pos[2]);
		hooks.Call(4, "hitEffect");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	bool ProjectilePosition(int32_t projectile, float (&pos)[3]) override {
		const CProjectile* p = P(projectile);
		if (p == nullptr) return false;
		pos[0] = p->pos.x; pos[1] = p->pos.y; pos[2] = p->pos.z;
		return true;
	}
	void ProjectileVelocity(int32_t projectile, float (&v)[3]) override {
		const CProjectile* p = P(projectile);
		if (p == nullptr) { v[0] = v[1] = v[2] = 0; return; }
		v[0] = p->speed.x; v[1] = p->speed.y; v[2] = p->speed.z;
	}
	// Spring.GetProjectileTarget
	ProjectileAim Aim(int32_t projectile) override {
		ProjectileAim a;
		const CProjectile* p = P(projectile);
		if (p == nullptr || !p->weapon) return a;
		const CWeaponProjectile* w = static_cast<const CWeaponProjectile*>(p);
		const CWorldObject* t = w->GetTargetObject();
		a.present = true;
		if (t == nullptr) {
			a.ground = true;
			a.type = 'g';
			const float3 tp = w->GetTargetPos();
			a.pos[0] = tp.x; a.pos[1] = tp.y; a.pos[2] = tp.z;
			return a;
		}
		a.id = t->id;
		if (dynamic_cast<const CUnit*>(t) != nullptr) a.type = 'u';
		else if (dynamic_cast<const CFeature*>(t) != nullptr) a.type = 'f';
		else a.type = 'p';
		return a;
	}
	// Spring.SpawnProjectile(weaponDef, { pos, speed, owner, team }); team nil: Gaia
	int32_t SpawnChild(int32_t weaponDef, const float (&pos)[3], const float (&v)[3], int32_t owner, int32_t team) override {
		asked += 1;
		if (!Check::MayWrite()) return NONE;
		ProjectileParams params;
		params.weaponDef = weaponDefHandler->GetWeaponDefByID(weaponDef);
		if (params.weaponDef == nullptr) return NONE;
		params.pos = float3(pos[0], pos[1], pos[2]);
		params.speed = float3(v[0], v[1], v[2]);
		params.ownerID = owner;
		params.teamID = team != NONE ? team : teamHandler.GaiaTeamID();
		const unsigned int id = WeaponProjectileFactory::LoadProjectile(params);   // KT1 lint: allow direct-write gated by MayWrite above (FrameStart, as the Lua)
		return id == static_cast<unsigned int>(-1) ? NONE : static_cast<int32_t>(id);
	}
	// Spring.SetProjectileTarget(child, ...) and the child's flight (GG.CmbProjectiles.flights)
	void SetAim(int32_t projectile, const ProjectileAim& aim) override {
		if (!Check::MayWrite()) return;
		CProjectile* p = P(projectile);
		if (p != nullptr && p->weapon) {
			CWeaponProjectile* w = static_cast<CWeaponProjectile*>(p);
			if (CWorldObject* old = w->GetTargetObject()) {
				w->DeleteDeathDependence(old, DepType(old));
				w->SetTargetObject(nullptr);
			}
			if (aim.ground) {
				w->SetTargetPos(float3(aim.pos[0], aim.pos[1], aim.pos[2]));
			} else {
				CWorldObject* t = nullptr;
				if (aim.type == 'u') t = U(aim.id);
				else if (aim.type == 'f') t = featureHandler.GetFeature(aim.id);
				else if (aim.type == 'p') t = P(aim.id);
				if (t != nullptr) {
					w->AddDeathDependence(t, DepType(t));
					w->SetTargetObject(t);
				}
			}
		}
		if (!hooks.Push(hooks.flightAim)) return;
		lua_pushnumber(hooks.L, projectile);
		if (aim.ground) {
			lua_pushnil(hooks.L);
			lua_pushnumber(hooks.L, aim.pos[0]); lua_pushnumber(hooks.L, aim.pos[1]); lua_pushnumber(hooks.L, aim.pos[2]);
			hooks.Call(5, "flightAim");   // KT1 lint: allow number-label the Lua arguments pushed
		} else {
			lua_pushnumber(hooks.L, aim.id);
			hooks.Call(2, "flightAim");   // KT1 lint: allow number-label the Lua arguments pushed
		}
	}
	bool SetWeave(int32_t projectile, float amplitude, int32_t everySteps) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.flightWeave)) return false;
		lua_pushnumber(hooks.L, projectile);
		lua_pushnumber(hooks.L, amplitude);
		lua_pushnumber(hooks.L, everySteps);
		return hooks.Call(3, "flightWeave");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	void DeleteProjectile(int32_t projectile) override {
		if (check) Check::Native(NAME, "split", projectile, 0, 0, static_cast<float>(asked));
		asked = 0;
		if (!Check::MayWrite()) return;
		if (CProjectile* p = P(projectile)) p->Delete();
	}
	void BurstProjectile(int32_t projectile) override {
		if (!Check::MayWrite()) return;
		if (CProjectile* p = P(projectile)) p->Collision();
	}

	// the death blast (BlastWorld): death_blast.lua's engine calls
	int32_t UnitDef(int32_t unit) override {
		const CUnit* u = U(unit);
		return (u != nullptr && u->unitDef != nullptr) ? u->unitDef->id : NONE;
	}
	bool BeingBuilt(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr && u->beingBuilt; }
	// Spring.GetUnitHealth's fifth: no unit is not "below 1"
	float BuildProgress(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr ? u->buildProgress : 1.0f; }
	bool Transported(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr && u->GetTransporter() != nullptr; }
	// Spring.GetUnitMoveTypeData(u).aircraftState: only the air move types have one
	AirState Air(int32_t unit) override {
		const CUnit* u = U(unit);
		const AAirMoveType* a = u != nullptr ? dynamic_cast<const AAirMoveType*>(u->moveType) : nullptr;
		if (a == nullptr) return AirState::NotAircraft;
		if (a->aircraftState == AAirMoveType::AIRCRAFT_LANDED) return AirState::Landed;
		if (a->aircraftState == AAirMoveType::AIRCRAFT_CRASHING) return AirState::Crashing;
		return AirState::Flying;
	}
	bool Velocity(int32_t unit, float (&v)[3]) override {
		const CUnit* u = U(unit);
		if (u == nullptr) { v[0] = v[1] = v[2] = 0; return false; }
		v[0] = u->speed.x; v[1] = u->speed.y; v[2] = u->speed.z;
		return true;
	}
	float GroundHeight(float x, float z) override { return CGround::GetHeightReal(x, z, true); }
	// Spring.SetUnitCrashing(u, true): a non-landed aircraft starts crashing; check: as it would be taken
	bool StartCrash(int32_t unit) override {
		CUnit* u = U(unit);
		AAirMoveType* a = u != nullptr ? dynamic_cast<AAirMoveType*>(u->moveType) : nullptr;
		if (a == nullptr) return false;
		if (!Check::MayWrite()) return a->aircraftState != AAirMoveType::AIRCRAFT_LANDED;
		if (a->aircraftState != AAirMoveType::AIRCRAFT_LANDED) a->SetState(AAirMoveType::AIRCRAFT_CRASHING);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
		return a->aircraftState == AAirMoveType::AIRCRAFT_CRASHING;
	}
	void SetNeutral(int32_t unit) override {
		if (!Check::MayWrite()) return;
		if (CUnit* u = U(unit)) u->SetNeutral(true);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
	}
	// Spring.GiveOrderToUnit(u, CMD.STOP, {}, 0)
	void StopOrder(int32_t unit) override {
		if (!Check::MayWrite()) return;
		CUnit* u = U(unit);
		if (u == nullptr || u->commandAI == nullptr) return;
		u->commandAI->GiveCommand(Command(CMD_STOP, 0), -1, true, true);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
	}
	// Spring.SetUnitSensorRadius(u, k, 0) for los, airLos, radar, sonar, seismic, in that order
	void SensorsOff(int32_t unit) override {
		if (!Check::MayWrite()) return;
		CUnit* u = U(unit);
		if (u == nullptr) return;
		u->ChangeLos(u->realLosRadius = 0, u->realAirLosRadius);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
		u->ChangeLos(u->realLosRadius, u->realAirLosRadius = 0);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
		u->radarRadius = 0; losHandler->KT1MarkSensors(u);         // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
		u->sonarRadius = 0; losHandler->KT1MarkSensors(u);         // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
		u->seismicRadius = 0; losHandler->KT1MarkSensors(u);       // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
	}
	// Spring.SetUnitShieldState(u, -1, false): the unit's shield weapon
	void ShieldOff(int32_t unit) override {
		if (!Check::MayWrite()) return;
		CUnit* u = U(unit);
		if (u == nullptr || u->shieldWeapon == nullptr) return;
		static_cast<CPlasmaRepulser*>(u->shieldWeapon)->SetEnabled(false);   // KT1 lint: allow direct-write a call-in listener has no SimContext: MayWrite gates it above
	}
	// Spring.DestroyUnit(u, false, false)
	void Destroy(int32_t unit) override {
		if (!Check::MayWrite()) return;
		if (CUnit* u = U(unit)) u->ForcedKillUnit(nullptr, false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write gated by MayWrite above (FrameStart, as the Lua)
	}
	// GG.RemoveWithoutBlast[u]; clear: the bridge clears the mark it read (on mode; in check the Lua clears its own)
	bool NoBlastMark(int32_t unit, bool clear) {
		if (!hooks.Push(hooks.noBlast)) return false;
		lua_pushnumber(hooks.L, unit);
		lua_pushboolean(hooks.L, clear);
		return hooks.Call(2, "noBlast");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	// GG.CargoDeath.NoBlast(u, weaponDefID): a read
	bool CargoNoBlast(int32_t unit, int32_t weaponDef) override {
		if (!hooks.Push(hooks.cargoNoBlast)) return false;
		lua_pushnumber(hooks.L, unit);
		lua_pushnumber(hooks.L, weaponDef);
		return hooks.Call(2, "cargoNoBlast");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	// GG.CargoDeath.Fall(u, team, attackerID, attackerTeam)
	void CargoFall(int32_t unit, int32_t team, int32_t attacker, int32_t attackerTeam) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.cargoFall)) return;
		lua_pushnumber(hooks.L, unit);
		lua_pushnumber(hooks.L, team);
		if (attacker != NONE) lua_pushnumber(hooks.L, attacker); else lua_pushnil(hooks.L);
		if (attackerTeam != NONE) lua_pushnumber(hooks.L, attackerTeam); else lua_pushnil(hooks.L);
		hooks.Call(4, "cargoFall");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	// GG.Shields.Blast(x, y, z, radius, damage, type or "ordinary", -1, u): the bubbles absorb, so not in check
	int32_t ShieldBlast(const float (&pos)[3], float radius, float damage, int32_t, int32_t source) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.shieldBlast)) return NONE;
		// the blast's def: a falling unit's own (a contact), else the def it had at its death (the id may be in use again)
		const CUnit* su = U(source);
		const auto it = deadDef.find(source);
		int32_t def = NONE;
		if (su != nullptr && !su->isDead && falling != nullptr && falling->Contains(source)) def = UnitDef(source);
		else if (it != deadDef.end()) def = it->second;
		else def = UnitDef(source);
		const std::string type = (def >= 0 && static_cast<size_t>(def) < blastType.size()) ? blastType[def] : std::string();
		lua_pushnumber(hooks.L, pos[0]); lua_pushnumber(hooks.L, pos[1]); lua_pushnumber(hooks.L, pos[2]);
		lua_pushnumber(hooks.L, radius);
		lua_pushnumber(hooks.L, damage);
		lua_pushstring(hooks.L, type.c_str());
		lua_pushnumber(hooks.L, source);
		return static_cast<int32_t>(hooks.CallNumber(7, "shieldBlast", static_cast<float>(NONE)));   // KT1 lint: allow number-label the Lua arguments pushed
	}
	float Shelter(int32_t shelter, int32_t unit, float amount) override {
		if (!hooks.Push(hooks.shelter)) return amount;
		lua_pushnumber(hooks.L, shelter);
		lua_pushnumber(hooks.L, unit);
		lua_pushnumber(hooks.L, amount);
		return hooks.CallNumber(3, "shelter", amount);   // KT1 lint: allow number-label the Lua arguments pushed
	}
	// REQ VET-001 R1: the native Veterancy when it runs, else GG.Vet.Credit
	void CreditKill(int32_t attacker, float mass) override {
		if (!Check::MayWrite()) return;
		if (Veterancy::Active()) { Veterancy::Credit(attacker, mass); return; }
		if (!hooks.Push(hooks.credit)) return;
		lua_pushnumber(hooks.L, attacker);
		lua_pushnumber(hooks.L, mass);
		hooks.Call(2, "credit");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	void CrashTrail(int32_t unit) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.crashTrail)) return;
		lua_pushnumber(hooks.L, unit);
		hooks.Call(1, "crashTrail");
	}
	void CrashBurst(const float (&pos)[3]) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.crashBurst)) return;
		lua_pushnumber(hooks.L, pos[0]); lua_pushnumber(hooks.L, pos[1] + burstLift); lua_pushnumber(hooks.L, pos[2]);
		hooks.Call(3, "crashBurst");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	void Scorch(const float (&pos)[3]) override {
		if (!Check::MayWrite() || !hooks.Push(hooks.scorch)) return;
		lua_pushnumber(hooks.L, pos[0]); lua_pushnumber(hooks.L, pos[1]); lua_pushnumber(hooks.L, pos[2]);
		hooks.Call(3, "scorch");   // KT1 lint: allow number-label the Lua arguments pushed
	}
	// the giant units' line (death_blast Blast's Spring.Echo)
	void LogBlast(const BlastRecord& b) override {
		if (!Check::MayWrite()) return;
		const ::UnitDef* ud = unitDefHandler->GetUnitDefByID(b.unitDef);
		LOG("[SPC14] %s blast of unit %d (%s) at (%.0f, %.0f) frame %d: %d units hit", BlastKindName(b.kind), b.unit,
		    ud != nullptr ? ud->name.c_str() : "?", b.pos[0], b.pos[2], b.step, static_cast<int>(b.hits.size()));
	}
	// GG.SpcExp.log's entry: { frame, unit, def, team, kind, x, y, z, radius, damage, hits = { [unit] = { dist, amount, team } } }
	void PushBlastLog(const BlastRecord& b) {
		if (!Check::MayWrite() || !hooks.Push(hooks.blastLog)) return;
		lua_State* L = hooks.L;
		lua_newtable(L);
		LuaPushNamedNumber(L, "frame", b.step);
		LuaPushNamedNumber(L, "unit", b.unit);
		LuaPushNamedNumber(L, "def", b.unitDef);
		LuaPushNamedNumber(L, "team", b.team);
		LuaPushNamedString(L, "kind", BlastKindName(b.kind));
		LuaPushNamedNumber(L, "x", b.pos[0]);
		LuaPushNamedNumber(L, "y", b.pos[1]);
		LuaPushNamedNumber(L, "z", b.pos[2]);
		LuaPushNamedNumber(L, "radius", b.radius);
		LuaPushNamedNumber(L, "damage", b.damage);
		lua_pushstring(L, "hits");
		lua_newtable(L);
		for (const BlastVictim& v : b.hits) {
			lua_pushnumber(L, v.unit);
			lua_newtable(L);
			LuaPushNamedNumber(L, "dist", v.distance);
			LuaPushNamedNumber(L, "amount", v.amount);
			LuaPushNamedNumber(L, "team", v.team);
			lua_rawset(L, -3);
		}
		lua_rawset(L, -3);
		hooks.Call(1, "blastLog");
	}

private:
	static DependenceType DepType(const CWorldObject* o) {
		if (dynamic_cast<const CSolidObject*>(o) != nullptr) return DEPENDENCE_WEAPONTARGET;
		if (dynamic_cast<const CWeaponProjectile*>(o) != nullptr) return DEPENDENCE_INTERCEPTTARGET;
		return DEPENDENCE_NONE;
	}
	std::vector<CUnit*> scratch;
};

} // namespace KT1::DamageWorldImpl

#endif
