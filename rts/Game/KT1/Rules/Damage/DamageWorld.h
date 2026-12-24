/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Damage: the engine World the Core calls and the synced Lua hooks, split from KT1Damage.cpp (the file-size
// limit). Included by KT1Damage.cpp only.

#ifndef KT1_RULES_DAMAGE_WORLD_H
#define KT1_RULES_DAMAGE_WORLD_H

#include <cmath>
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Core/Damage/DamageSave.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/FxEvents/FxRuleAdapter.h"
#include "Game/KT1/Draw/ShotFollower/ShotPieces.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/Carry/CarryGlide.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Projectiles/ProjectilesApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Veterancy/VetApi.h"
#include "Game/KT1/Rules/VisionPoints/VisionPointsApi.h"
#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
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
#include "Map/MapInfo.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include <algorithm>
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

// the one synced Lua function the rule calls: a development gadget's blast log (GG.SpcExp.keepLog). Its ref is dropped, never
// unref'd: the state may be gone, or a new one at its address.
struct LuaHooks {
	lua_State* L = nullptr;
	int blastLog = LUA_NOREF;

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
};

constexpr int BLAST_LOG_AT = HOOK_COUNT - 1;   // its place among a save's hook refs (the others are gone)

inline void UnitsExact(const float3& mins, const float3& maxs, std::vector<CUnit*>& out) {
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, mins, maxs);
	out.assign(q.units->begin(), q.units->end());
}
// the same by the mid point, for searches that keep units by it (DS-000146)
inline void UnitsExactMid(const float3& mins, const float3& maxs, std::vector<CUnit*>& out) {
	QuadFieldQuery q;
	quadField.GetUnitsExactMid(q, mins, maxs);
	out.assign(q.units->begin(), q.units->end());
}

class EngineWorld final : public BlastWorld {
public:
	LuaHooks hooks;
	int32_t scorchWeapon = NONE;                 // sp_death_unit: a crash's mark
	float burstLift = 0;                         // elmos the crash burst is raised (look only)
	std::vector<std::string> blastType;          // by unit def: the damage type its blast names, for the shields
	std::map<int32_t, int32_t> deadDef;          // unit -> its def at death, for a blast that goes off after it
	bool luaLog = false;                         // the blastLog hook asked (GG.SpcExp.keepLog)
	const Core::SortedIdList* falling = nullptr; // the units falling: a contact blast's unit is alive and its own
	float truceUntil = 0;                        // frames: game_options' truceUntil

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
	bool Facing(int32_t unit, float (&dir)[2]) override {
		const CUnit* u = U(unit);
		if (u == nullptr) return false;
		const float len = std::sqrt(u->frontdir.x * u->frontdir.x + u->frontdir.z * u->frontdir.z);
		if (len <= 0.0f) return false;
		dir[0] = u->frontdir.x / len; dir[1] = u->frontdir.z / len;
		return true;
	}
	// Spring.GetUnitsInSphere: the quad field's units in the box, by mid position; intel's fakes left out
	void UnitsInSphere(const float (&p)[3], float radius, std::vector<int32_t>& out) override {
		const float3 c(p[0], p[1], p[2]);
		const float r2 = radius * radius;
		UnitsExactMid(float3(p[0] - radius, 0.0f, p[2] - radius), float3(p[0] + radius, 0.0f, p[2] + radius), scratch);
		for (const CUnit* u : scratch)
			if (!Fakes::Is(u) && u->midPos.SqDistance(c) <= r2) out.push_back(u->id);
	}
	// the explosion's own test (CGameHelper::DoExplosionDamage): the distance to the unit's collision volume, the edge inside
	void UnitsInBlast(const float (&p)[3], float radius, std::vector<int32_t>& out) override {
		const float3 c(p[0], p[1], p[2]);
		blastUnits.clear(); blastFeatures.clear();
		quadField.GetBlastTargets(c, radius, blastUnits, blastFeatures);
		for (const CUnit* u : blastUnits) {
			if (Fakes::Is(u)) continue;
			const CollisionVolume* vol = u->GetCollisionVolume(nullptr);
			if (vol->GetPointSurfaceDistance(u, nullptr, c) <= radius || vol->InBlastCube(u, nullptr, c, radius)) out.push_back(u->id);
		}
		std::sort(out.begin(), out.end());   // DESIGN: ascending ids, a synced order
	}
	// a single plant is left out: PlantFall rolls the death's own damage as it fells it (FellIgnite), and an immediate blast comes first
	void DamageFeaturesInBlast(const float (&p)[3], float radius, float damage, int32_t weaponDef, bool byPosition, int32_t shelter) override {
		Doors::DamageFeatures(p, radius, damage, weaponDef, byPosition, false, shelter);
	}
	void UnitsInCylinder(float x, float z, float radius, std::vector<int32_t>& out) override {
		const float r2 = radius * radius;
		UnitsExactMid(float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius), scratch);
		for (const CUnit* u : scratch)
			if (!Fakes::Is(u) && u->midPos.SqDistance2D(float3(x, 0.0f, z)) <= r2) out.push_back(u->id);
	}
	// Spring.AddUnitDamage(unit, amount, 0, attacker, weaponDef)
	void AddDamage(int32_t unit, float amount, int32_t attacker, int32_t weaponDef) override {
		CUnit* u = U(unit);
		if (u == nullptr) return;
		DamageArray damages;
		damages.Set(u->armorType, amount);
		u->DoDamage(damages, ZeroVector, U(attacker), weaponDef, -1);   // KT1 lint: allow direct-write a call-in listener has no SimContext
	}
	int32_t UnitDefOf(int32_t unit) override { const CUnit* u = U(unit); return u != nullptr && u->unitDef != nullptr ? u->unitDef->id : NONE; }
	// footprints that share a side: touching (within one square) on one axis, overlapping by more than half on the other
	void WallsBeside(int32_t unit, std::vector<int32_t>& out) override {
		const CUnit* w = U(unit);
		if (w == nullptr) return;
		const float hx = w->xsize * SQUARE_SIZE * 0.5f, hz = w->zsize * SQUARE_SIZE * 0.5f;
		UnitsExact(float3(w->pos.x - 3 * hx, 0.0f, w->pos.z - 3 * hz), float3(w->pos.x + 3 * hx, 0.0f, w->pos.z + 3 * hz), scratch);   // DESIGN: one footprint each way
		for (const CUnit* u : scratch) {
			if (u == w || u->isDead || Fakes::Is(u)) continue;
			const std::string* code = u->unitDef != nullptr ? Param(u->unitDef->customParams, "eco_code") : nullptr;
			if (code == nullptr || code->find("-WALL-") == std::string::npos) continue;
			const float dx = std::fabs(u->pos.x - w->pos.x), dz = std::fabs(u->pos.z - w->pos.z);
			const float sx = hx + u->xsize * SQUARE_SIZE * 0.5f, sz = hz + u->zsize * SQUARE_SIZE * 0.5f;
			if ((dx <= sx + SQUARE_SIZE && dz < sz * 0.5f) || (dz <= sz + SQUARE_SIZE && dx < sx * 0.5f)) out.push_back(u->id);
		}
		std::sort(out.begin(), out.end());   // DESIGN: ascending ids, a synced order
	}
	// a dead or falling unit meets neither shells nor beams (RR-7). PARITY:lua/sim/Unit.lua:1549, 1669-1673 (DisallowCollisions).
	// The pointer does not ask the ray bit (TraceRay::GuiTraceRay)
	void ClearBlocking(int32_t unit) override {
		CUnit* u = U(unit);
		if (u == nullptr) return;
		u->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		u->UnBlock();
		u->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
		u->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);
	}
	void Show(const DotTick& tick) override { DisplayEvents::Send(tick); }
	void HitEffect(int32_t weaponDef, const float (&pos)[3], Core::Projectiles::HitEnd end) override {
		const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(weaponDef);
		const std::string* hit = wd != nullptr ? Param(wd->customParams, "fx_hit") : nullptr;
		if (hit != nullptr)
			Fx::Spawn(*hit, float3(pos[0], pos[1], pos[2]), float3(0.0f, 1.0f, 0.0f), Core::Fx::ParsePriority("hit"), 0.0f, end);
	}
	void SplitEffect(int32_t weaponDef, const float (&pos)[3]) override {
		const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(weaponDef);
		const std::string* look = wd != nullptr ? Param(wd->customParams, "fx_split") : nullptr;
		if (look != nullptr)
			Fx::Spawn(*look, float3(pos[0], pos[1], pos[2]), float3(0.0f, 1.0f, 0.0f), Core::Fx::ParsePriority("hit"), 0.0f, Core::Projectiles::HitEnd());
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
	ProjectileAim GroundAim(int32_t projectile) override {
		ProjectileAim a = Aim(projectile);
		if (ProjectilesApi::AimPoint(projectile, a.pos)) {
			a.present = true;
		} else if (a.present && !a.ground) {   // no flight: where the engine's target is
			const CWorldObject* t = static_cast<const CWeaponProjectile*>(P(projectile))->GetTargetObject();
			a.pos[0] = t->pos.x; a.pos[1] = t->pos.y; a.pos[2] = t->pos.z;
		}
		a.id = NONE;
		a.type = 'g';
		a.ground = true;
		return a;
	}
	// Spring.SpawnProjectile(weaponDef, { pos, speed, owner, team }); team nil: Gaia
	void SplitPiece(int32_t projectile) override { KT1::Shots::pieceMarks.Made(projectile); }
	int32_t SpawnChild(int32_t weaponDef, const float (&pos)[3], const float (&v)[3], int32_t owner, int32_t team) override {
		ProjectileParams params;
		params.weaponDef = weaponDefHandler->GetWeaponDefByID(weaponDef);
		if (params.weaponDef == nullptr) return NONE;
		params.pos = float3(pos[0], pos[1], pos[2]);
		params.speed = float3(v[0], v[1], v[2]);
		params.ownerID = owner;
		params.teamID = team != NONE ? team : teamHandler.GaiaTeamID();
		if (params.weaponDef->type == "AircraftBomb")   // a shell takes its fall from its maker (CBombDropper::FireImpl); without it a bomblet rose for good (L22122)
			params.gravity = params.weaponDef->myGravity == 0 ? mapInfo->map.gravity : -params.weaponDef->myGravity;
		if (params.weaponDef->projectileType == WEAPON_TORPEDO_PROJECTILE) {   // a torpedo without a life explodes on its first step in the water
			const auto& cp = params.weaponDef->customParams;
			const auto it = cp.find("split_child_self_destruct");   // its countdown ends it, not its flight time
			const float countdown = it != cp.end() ? static_cast<float>(std::atof(it->second.c_str())) : 0;
			params.ttl = std::max(params.weaponDef->flighttime, static_cast<int>(std::ceil(countdown * GAME_SPEED)) + 1);
		}
		const unsigned int id = WeaponProjectileFactory::LoadProjectile(params);   // KT1 lint: allow direct-write FrameStart, as the Lua
		return id == static_cast<unsigned int>(-1) ? NONE : static_cast<int32_t>(id);
	}
	// Spring.SetProjectileTarget(child, ...) and the child's flight (GG.CmbProjectiles.flights)
	void SetAim(int32_t projectile, const ProjectileAim& aim) override {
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
		if (aim.ground) ProjectilesApi::SetAimAt(projectile, aim.pos);
		else ProjectilesApi::SetAim(projectile, aim.id);
	}
	void FlyFree(int32_t projectile, const float (&v)[3], float fall) override {
		ProjectilesApi::Release(projectile);
		CProjectile* p = P(projectile);
		if (p == nullptr) return;
		p->SetVelocityAndSpeed(float3(v[0], v[1], v[2]));   // KT1 lint: allow direct-write FrameStart, as SpawnChild
		p->mygravity = -fall;                               // KT1 lint: allow direct-write FrameStart, as SpawnChild
	}
	int32_t ProjectileTeam(int32_t projectile) override {
		const CProjectile* p = P(projectile);
		return p != nullptr && teamHandler.IsValidTeam(p->GetTeamID()) ? static_cast<int32_t>(p->GetTeamID()) : NONE;
	}
	void LeaveSight(int32_t team, float x, float z, float r, float seconds) override {
		if (team != NONE) VisionPointsApi::Leave(team, x, z, r, seconds);
	}
	bool SetWeave(int32_t projectile, float amplitude, int32_t everySteps) override {
		return ProjectilesApi::SetWeave(projectile, amplitude, everySteps);
	}
	void DeleteProjectile(int32_t projectile) override {
		if (CProjectile* p = P(projectile)) p->Delete();
	}
	void BurstProjectile(int32_t projectile) override {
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
		if (a->aircraftState == AAirMoveType::AIRCRAFT_TAKEOFF) return AirState::Rising;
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
	float Random() override { return gsRNG.NextFloat(); }
	bool LeavePad(int32_t unit) override { return CarryPads::LetGo(unit); }
	// Spring.SetUnitCrashing(u, true): a non-landed aircraft starts crashing
	bool StartCrash(int32_t unit) override {
		CUnit* u = U(unit);
		AAirMoveType* a = u != nullptr ? dynamic_cast<AAirMoveType*>(u->moveType) : nullptr;
		if (a == nullptr) return false;
		if (a->aircraftState != AAirMoveType::AIRCRAFT_LANDED) a->SetState(AAirMoveType::AIRCRAFT_CRASHING);   // KT1 lint: allow direct-write a call-in listener has no SimContext
		return a->aircraftState == AAirMoveType::AIRCRAFT_CRASHING;
	}
	void SetNeutral(int32_t unit) override {
		if (CUnit* u = U(unit)) u->SetNeutral(true);   // KT1 lint: allow direct-write a call-in listener has no SimContext
	}
	// Spring.GiveOrderToUnit(u, CMD.STOP, {}, 0)
	void StopOrder(int32_t unit) override {
		CUnit* u = U(unit);
		if (u == nullptr || u->commandAI == nullptr) return;
		u->commandAI->GiveCommand(Command(CMD_STOP, 0), -1, true, true);   // KT1 lint: allow direct-write a call-in listener has no SimContext
	}
	// Spring.SetUnitSensorRadius(u, k, 0) for los, airLos, radar, sonar, seismic, in that order
	void SensorsOff(int32_t unit) override {
		CUnit* u = U(unit);
		if (u == nullptr) return;
		u->ChangeLos(u->realLosRadius = 0, u->realAirLosRadius);   // KT1 lint: allow direct-write a call-in listener has no SimContext
		u->ChangeLos(u->realLosRadius, u->realAirLosRadius = 0);   // KT1 lint: allow direct-write a call-in listener has no SimContext
		u->radarRadius = 0; losHandler->KT1MarkSensors(u);         // KT1 lint: allow direct-write a call-in listener has no SimContext
		u->sonarRadius = 0; losHandler->KT1MarkSensors(u);         // KT1 lint: allow direct-write a call-in listener has no SimContext
		u->seismicRadius = 0; losHandler->KT1MarkSensors(u);       // KT1 lint: allow direct-write a call-in listener has no SimContext
	}
	// Spring.SetUnitShieldState(u, -1, false): the unit's shield weapon
	void ShieldOff(int32_t unit) override {
		CUnit* u = U(unit);
		if (u == nullptr || u->shieldWeapon == nullptr) return;
		static_cast<CPlasmaRepulser*>(u->shieldWeapon)->SetEnabled(false);   // KT1 lint: allow direct-write a call-in listener has no SimContext
	}
	// MOV-014: a step crossing a bubble's surface: the shield takes its share and a SupCom wreck bounces off the surface
	float CrashBounce(int32_t unit, const float (&prev)[3], const float (&pos)[3], float damage, float retain) override {
		float surface[3] = {}, normal[3] = {};
		const float take = ShieldsApi::CrashBounce(unit, prev, pos, damage, surface, normal);
		if (take > 0) {
			const CUnit* u = U(unit);
			if (auto* m = u != nullptr ? dynamic_cast<CSupComAirMoveType*>(u->moveType) : nullptr)   // non-SupCom crashers do not bounce
				m->BounceFall(float3(surface[0], surface[1], surface[2]), float3(normal[0], normal[1], normal[2]), retain);   // KT1 lint: allow direct-write a call-in listener has no SimContext
		}
		return take;
	}
	float CrashCross(int32_t unit, const float (&prev)[3], const float (&pos)[3], float damage) override {
		float surface[3] = {}, normal[3] = {};
		return ShieldsApi::CrashBounce(unit, prev, pos, damage, surface, normal);   // the strike only: a giant does not bounce
	}
	// Spring.DestroyUnit(u, false, false)
	void Destroy(int32_t unit) override {
		if (CUnit* u = U(unit)) u->ForcedKillUnit(nullptr, false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write FrameStart, as the Lua
	}
	// GG.RemoveWithoutBlast[u]; clear: the bridge clears the mark it read
	bool NoBlastMark(int32_t unit, bool clear) {
		if (!EcoFrameApi::HasNoBlast(unit)) return false;
		if (clear) EcoFrameApi::NoBlast(unit, false);
		return true;
	}
	// GG.CargoDeath.NoBlast(u, weaponDefID): a read
	bool CargoNoBlast(int32_t unit, int32_t weaponDef) override {
		CargoDeath* r = CargoDeath::Find();
		return r != nullptr && r->NoBlast(unit, weaponDef);
	}
	// GG.CargoDeath.Fall(u, team, attackerID, attackerTeam)
	void CargoFall(int32_t unit, int32_t team, int32_t attacker, int32_t attackerTeam) override {
		if (CargoDeath* r = CargoDeath::Find()) r->FallStarted(unit, team, attacker, attackerTeam);
	}
	// GG.Shields.Blast(x, y, z, radius, damage, type or "ordinary", -1, u)
	int32_t ShieldBlast(const float (&pos)[3], float radius, float damage, int32_t, int32_t source) override {
		if (!ShieldsApi::Active()) return NONE;
		// the blast's def: a falling unit's own (a contact), else the def it had at its death (the id may be in use again)
		const CUnit* su = U(source);
		const auto it = deadDef.find(source);
		int32_t def = NONE;
		if (su != nullptr && !su->isDead && falling != nullptr && falling->Contains(source)) def = UnitDef(source);
		else if (it != deadDef.end()) def = it->second;
		else def = UnitDef(source);
		const std::string type = (def >= 0 && static_cast<size_t>(def) < blastType.size()) ? blastType[def] : std::string();
		// the Lua passed -1, every army: own and enemy bubbles absorb a death or crash blast (DS-000012)
		return ShieldsApi::Blast(pos, radius, damage, KT1::Core::Shields::EVERY_ARMY, source, type.empty() ? "ordinary" : type.c_str());
	}
	float Shelter(int32_t shelter, int32_t unit, float amount) override { return ShieldsApi::Shelter(shelter, unit, amount); }
	void FollowUpShield(int32_t weaponDef, const float (&pos)[3], float radius, float amount, int32_t attacker) override {
		ShieldsApi::FollowUp(weaponDef, pos, radius, amount, attacker);
	}
	// REQ VET-001 R1
	void CreditKill(int32_t victim, int32_t team, int32_t attacker, float mass) override {
		Veterancy::PayKill(victim, team, attacker, mass);   // DS-000021: shared by damage dealt, as VeterancyDispersal
	}
	void CrashTrail(int32_t unit) override { Fx::Crash(unit); }
	void CrashBurst(const float (&pos)[3]) override {
		Fx::ForwardBlast(Core::Fx::ParseBlastClass("tank_shell"), Core::Fx::ParseBlastFamily("cannon"), Core::Fx::Faction::Human,
			float3(pos[0], pos[1] + burstLift, pos[2]));
	}
	void Scorch(const float (&pos)[3]) override {
		if (scorchWeapon == NONE || !Fx::Active()) return;
		Core::Fx::Scorch e;
		e.weaponDef = scorchWeapon;
		e.pos = {pos[0], pos[1], pos[2]};
		e.source = Core::Fx::ScorchSource::Death;
		DisplayEvents::Send(e);
	}
	// the giant units' line (death_blast Blast's Spring.Echo)
	void LogBlast(const BlastRecord& b) override {
		const ::UnitDef* ud = unitDefHandler->GetUnitDefByID(b.unitDef);
		LOG("[SPC14] %s blast of unit %d (%s) at (%.0f, %.0f) frame %d: %d units hit", BlastKindName(b.kind), b.unit,
		    ud != nullptr ? ud->name.c_str() : "?", b.pos[0], b.pos[2], b.step, static_cast<int>(b.hits.size()));
	}
	// GG.SpcExp.log's entry: { frame, unit, def, team, kind, x, y, z, radius, damage, hits = { [unit] = { dist, amount, team } } }
	void PushBlastLog(const BlastRecord& b) {
		if (!hooks.Push(hooks.blastLog)) return;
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
	std::vector<CUnit*> blastUnits;          // UnitsInBlast's query
	std::vector<CFeature*> blastFeatures;
};

} // namespace KT1::DamageWorldImpl

#endif
