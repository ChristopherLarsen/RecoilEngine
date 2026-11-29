/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Damage (version 1). The combat damage rules of cmb_damage.lua and cmb_impact_patterns.lua (REQ CMB-006,
// CMB-008, CMB-022) in the engine: the UnitPreDamaged rules, the area hit of the window bombs, damage over time, the
// two-stage and incendiary patterns, the torpedoes that split on water, and the death blasts and falls of death_blast.lua
// (REQ SPC-014, CMB-008 R5 and R7, MOV-014; Core/Damage/BlastState, step S21b).
//
// Replaces:   cmb_damage; cmb_impact_patterns; death_blast (each stands down when this is on: Spring.KT1.Mode("Damage") == "on";
//             death_blast keeps a bridge: GG.SpcExp, GG.RemoveWithoutBlast and the hooks below)
// Switch:     mod option kt1_damage = 0 / 1 / check; unset: the family's kt1_fam_combat
// Config:     gamedata/kt1/damage.lua (it reads the tables the gadgets read), or data/kt1/damage.json
// Hooks:      AllowChain PreDamage order 0: DamageRules, then PatternRules (the Lua layers -10 and -9); impulse factor 0.
//             SimHooks: Explosion (SplashExplosion, then PatternImpact), ProjectileCreated, ProjectileDestroyed,
//             UnitDestroyed (the unit stops blocking; its death blast), UnitDamaged (the fall of an aircraft at its killing hit).
// Phase:      the gadgets' GameFrame once they call Drive(): Run("dot") from cmb_damage (-10): RunDotPulses;
//             Run("patterns") from cmb_impact_patterns (-9): RunSplits, RunPatternPulses; Run("blasts") from death_blast
//             (0): RunBlasts. Undriven: all at FrameStart. FrameStart always takes the UnitCreated events (death_blast's).
// Check:      compute only; every World write asks Check::MayWrite. Keys (docs/engine/rules/damage.md):
//               UnitPreDamaged (unit, projectile, weapon def)   AllowChain against cmb_impact_patterns' answer
//               AddDamage (unit, weapon def, n-th of the pair this step)  the amount fed to the engine
//               lastKill (unit)                                 the killing hit's amount
//               split (parent projectile)                       the children asked for
//               blast (unit, BlastKind)                         units hit, and their amounts summed in first-hit order
//               fall (unit)                                     the step of the killing hit that started the fall
//             A blast hit (AddDamage with the blast weapon, blast) carries input 0: in check the rule cannot ask the shields
//             (GG.Shields.Blast absorbs), so a hit the Lua's bubbles sheltered (input 1) is unmatched, not a difference.
//             In check the Lua gives the damage; Spring.KT1.Damage.Within tells the rule which of its own
//             (dot, splash, stage) a hit is, and that a child spawn is the Lua's (spawn).
// Lua (synced handles only):
//   Spring.KT1.Damage.Hooks({ flightAim = fn(projectileID, unitID | nil, x, y, z), flightWeave = fn(projectileID,
//                             elmos, everyFrames) -> bool, hitEffect = fn(weaponDefID, x, y, z), dotTick = fn(unit, x, y, z,
//                             radius), and the death blast's: noBlast = fn(unitID, clear) -> bool (GG.RemoveWithoutBlast),
//                             cargoNoBlast = fn(unitID, weaponDefID) -> bool, cargoFall = fn(unitID, team, attacker,
//                             attackerTeam), shieldBlast = fn(x, y, z, radius, damage, type, unitID) -> handle | nil,
//                             shelter = fn(handle, unitID, amount) -> amount, credit = fn(attacker, mass) (no native
//                             Veterancy), crashTrail = fn(unitID), crashBurst = fn(x, y, z), scorch = fn(x, y, z),
//                             blastLog = fn(entry) })     a later call replaces only the keys it gives
//   Spring.KT1.Damage.Within(kind, on)                kind "dot", "splash", "stage" or "spawn"; check mode only
//   Spring.KT1.Damage.LastKill(unitID)                -> amount, before, max | nothing
//   Spring.KT1.Damage.Splits()                        -> torpedoes that split
//   Spring.KT1.Damage.Drive()                         the passes run from Run, at the gadgets' places (on and check)
//   Spring.KT1.Damage.Run(pass)                       "dot", "patterns" or "blasts": that pass for this step
//   Spring.KT1.Damage.BlastRecord(unitID)             -> crashing step, kill attacker, team, step, contact step, x, y, z,
//                                                        from (nil where none: GG.SpcExp.crashing, crashKill, crashContact)
//   Spring.KT1.Damage.BlastWork()                     -> steps with worked-out falls (GG.SpcExp.work)
//   Spring.KT1.Damage.BlastLog(on)                    every blast to the blastLog hook (GG.SpcExp.keepLog, tests)
//   Spring.KT1.Damage.BlastCreated(unitID), BlastDamaged(unitID, attackerID, attackerTeam, paralyzer),
//   BlastDied(unitID, weaponDefID)                    once driven: death_blast's call-ins at its place (layer 0, after
//                                                        spc_cargo removes a carrier's stored aircraft), not the listeners
// Determinism: the Core's lists in schedule or id order; unit queries in the engine's quad-field order, as the Lua's.
// Doc:        game-build docs/engine/rules/damage.md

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

namespace KT1 {
namespace {

using namespace Core::Damage;
using Core::SimHost::EventType;
using Core::SimHost::Phase;

constexpr const char* NAME = "Damage";
constexpr const char* TRUCE_OPTION = "truce";       // game_options.lua: O.Number("truce", 0), seconds (truce, else opt_truce)

// Lua's tonumber on a custom param; `fallback` when absent or not a number
float Number(const spring::unordered_map<std::string, std::string>& cp, const char* key, float fallback, bool* found = nullptr) {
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

const std::string* Param(const spring::unordered_map<std::string, std::string>& cp, const char* key) {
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

// REQ CMB-008 R4: the engine's damage sources that are removals (death_blast NO_BLAST)
bool Removal(int weaponDefID) {
	switch (-weaponDefID) {
		case CSolidObject::DAMAGE_RECLAIMED:
		case CSolidObject::DAMAGE_TRANSPORT_KILLED:
		case CSolidObject::DAMAGE_FACTORY_KILLED:
		case CSolidObject::DAMAGE_FACTORY_CANCEL:
		case CSolidObject::DAMAGE_CONSTRUCTION_DECAY:
		case CSolidObject::DAMAGE_TURNED_INTO_FEATURE: return true;
		default: return false;
	}
}

// the damage type a def's blast names (spc_death.lua), "" for none: only the shields need the name
std::string BlastTypeName(const BlastDefSource& s, const DamageConfig& c) {
	auto rest = [](const std::string& v, size_t fields, bool& ok) {   // the text after `fields` comma-separated fields
		size_t at = 0;
		for (size_t i = 0; i + 1 < fields; ++i) {
			const size_t comma = v.find(',', at);
			if (comma == std::string::npos) { ok = false; return std::string(); }
			at = comma + 1;
		}
		const size_t comma = v.find(',', at);
		ok = true;
		if (comma == std::string::npos) return std::string();
		size_t b = comma + 1;
		while (b < v.size() && (v[b] == ' ' || v[b] == '\t')) ++b;
		return v.substr(b);
	};
	const BlastDef probe = MakeBlastDef(s, c, ArmourTable{});
	if (!probe.present) return std::string();
	bool ok = false;
	if (probe.kind == BlastKind::Structure) {
		BlastDefSource only = s;                                   // spc_death Two: the custom param, when its numbers parse
		only.code.clear();
		if (!s.deathBlast2.empty() && MakeBlastDef(only, c, ArmourTable{}).present) {
			std::string r = rest(s.deathBlast2, 4, ok);   // KT1 lint: allow number-label spc_death Two: four numbers, then the type
			if (ok) return r;
		}
		for (const StructureBlast& b : c.structure_blasts) if (b.code == s.code) return b.damage_type;
		return std::string();
	}
	if (!s.deathBlast.empty()) return rest(s.deathBlast, 2, ok);   // KT1 lint: allow number-label spc_death Split: two numbers, then the type
	for (const BlastByCode& b : c.blasts) if (b.code == s.code) return b.damage_type;
	return std::string();
}

void UnitsExact(const float3& mins, const float3& maxs, std::vector<CUnit*>& out) {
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

class DamageRule : public Rule {
public:
	// the last three: on by default (no), honours the check-mode contract (yes), sees intel's fakes (no)
	DamageRule() : Rule({NAME, 1, true, "cmb_damage; cmb_impact_patterns; death_blast", false, true, false}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	// gamedata/kt1/damage.lua: the values the gadgets read (cmb_values.lua, eco_values.lua V.pattern)
	void LoadConfig(const LuaTable& t) override {
		DamageConfig& c = config;
		c.elmos_per_mu = t.GetFloat("elmos_per_mu", c.elmos_per_mu);
		c.death_threshold = t.GetFloat("death_threshold", c.death_threshold);
		c.splash_query_pad = t.GetFloat("splash_query_pad", c.splash_query_pad);
		if (t.KeyExists("splash_codes")) {
			const LuaTable codes = t.SubTable("splash_codes");
			c.splash_codes.clear();
			for (int i = 1; i <= codes.GetLength(); ++i) c.splash_codes.push_back({codes.GetString(i, "")});
		}
		c.two_stage_first_fraction = t.GetFloat("two_stage_first_fraction", c.two_stage_first_fraction);
		c.two_stage_second_fraction = t.GetFloat("two_stage_second_fraction", c.two_stage_second_fraction);
		c.two_stage_second_delay_s = t.GetFloat("two_stage_second_delay_s", c.two_stage_second_delay_s);
		c.weave_hold_s = t.GetFloat("weave_hold_s", c.weave_hold_s);
		c.weave_start_amplitude_mu = t.GetFloat("weave_start_amplitude_mu", c.weave_start_amplitude_mu);
		c.weave_step_s = t.GetFloat("weave_step_s", c.weave_step_s);
		c.weave_end_amplitude_mu = t.GetFloat("weave_end_amplitude_mu", c.weave_end_amplitude_mu);
		c.weave_end_frequency = t.GetFloat("weave_end_frequency", c.weave_end_frequency);
		if (t.KeyExists("weave_steps")) {
			const LuaTable steps = t.SubTable("weave_steps");
			c.weave_steps.clear();
			for (int i = 1; i <= steps.GetLength(); ++i) c.weave_steps.push_back({steps.GetFloat(i, 0.0f)});
		}
		// the death blast (death_blast.lua, spc_death.lua, cmb_values.lua, t4_values.lua)
		c.death_delay_s = t.GetFloat("death_delay_s", c.death_delay_s);
		c.land_death_to_wreck_s = t.GetFloat("land_death_to_wreck_s", c.land_death_to_wreck_s);
		c.death_blast_beat_s = t.GetFloat("death_blast_beat_s", c.death_blast_beat_s);
		c.fall_gravity_mu_s2 = t.GetFloat("fall_gravity_mu_s2", c.fall_gravity_mu_s2);
		c.giant_tier = t.GetInt("giant_tier", c.giant_tier);
		if (t.KeyExists("armour")) {
			const LuaTable list = t.SubTable("armour");
			c.armour.clear();
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable e = list.SubTable(i);
				ArmourClass a;
				a.name = e.GetString("name", "");
				const LuaTable mults = e.SubTable("mults");
				for (int j = 1; j <= mults.GetLength(); ++j) {
					const LuaTable m = mults.SubTable(j);
					ArmourMult x;
					x.type = m.GetString("type", "");
					x.mult = m.GetFloat("mult", x.mult);
					a.mults.push_back(x);
				}
				c.armour.push_back(a);
			}
		}
		if (t.KeyExists("blasts")) {
			const LuaTable list = t.SubTable("blasts");
			c.blasts.clear();
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable e = list.SubTable(i);
				BlastByCode b;
				b.code = e.GetString("code", "");
				b.damage = e.GetFloat("damage", b.damage);
				b.radius_mu = e.GetFloat("radius_mu", b.radius_mu);
				b.damage_type = e.GetString("damage_type", "");
				c.blasts.push_back(b);
			}
		}
		if (t.KeyExists("structure_blasts")) {
			const LuaTable list = t.SubTable("structure_blasts");
			c.structure_blasts.clear();
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable e = list.SubTable(i);
				StructureBlast b;
				b.code = e.GetString("code", "");
				b.inner_damage = e.GetFloat("inner_damage", b.inner_damage);
				b.inner_radius_mu = e.GetFloat("inner_radius_mu", b.inner_radius_mu);
				b.outer_damage = e.GetFloat("outer_damage", b.outer_damage);
				b.outer_radius_mu = e.GetFloat("outer_radius_mu", b.outer_radius_mu);
				b.damage_type = e.GetString("damage_type", "");
				c.structure_blasts.push_back(b);
			}
		}
	}

	void Start() override {
		check = SwitchMode() == Mode::Check;
		world.check = check;
		world.truceUntil = TruceSeconds() * static_cast<float>(GAME_SPEED);
		params = MakeParams(config, GAME_SPEED);
		BuildDefs();
		const WeaponDef* blastWd = weaponDefHandler->GetWeaponDef(config.blast_weapon);
		blastParams = MakeBlastParams(config, GAME_SPEED, blastWd != nullptr ? blastWd->id : NONE);
		world.blastWeaponDef = blastParams.weaponDef;
		world.burstLift = config.crash_burst_lift;
		state.Init(MAX_UNITS);
		blast.Init(MAX_UNITS);
		world.falling = &blast.falling;
		blast.keepLog = check;                                                         // check: each blast is compared
		Register();
		LOG("[KT1] %s: %d weapon defs with rules, %d split, %d splash, %d unit defs with a death blast; mode=%s", NAME, ruled,
		    splitDefs, splashDefs, blastDefsCount, ModeName(SwitchMode()));
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Hooks", LHooks);
		LuaPushRawNamedCFunc(L, "Within", LWithin);
		LuaPushRawNamedCFunc(L, "LastKill", LLastKill);
		LuaPushRawNamedCFunc(L, "Splits", LSplits);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "BlastRecord", LBlastRecord);
		LuaPushRawNamedCFunc(L, "BlastWork", LBlastWork);
		LuaPushRawNamedCFunc(L, "BlastLog", LBlastLog);
		LuaPushRawNamedCFunc(L, "BlastCreated", LBlastCreated);
		LuaPushRawNamedCFunc(L, "BlastDamaged", LBlastDamaged);
		LuaPushRawNamedCFunc(L, "BlastDied", LBlastDied);
	}

private:
	static float TruceSeconds() {
		const auto& opts = CGameSetup::GetModOptions();
		auto it = opts.find(TRUCE_OPTION);
		if (it == opts.end() || it->second.empty()) it = opts.find(std::string("opt_") + TRUCE_OPTION);   // O.Raw
		if (it == opts.end() || it->second.empty()) return 0;
		const char* s = it->second.c_str();
		char* end = nullptr;
		const float v = std::strtof(s, &end);
		while (end != s && std::isspace(static_cast<unsigned char>(*end))) ++end;
		return (end == s || *end != '\0') ? 0.0f : v;                                  // tonumber: the whole string, else the default
	}

	void BuildDefs() {
		const auto& wds = weaponDefHandler->GetWeaponDefsVec();
		defs.weapons.assign(wds.size(), WeaponRules{});
		ruled = splitDefs = splashDefs = 0;
		for (const WeaponDef& wd : wds) {
			if (wd.id < 0 || static_cast<size_t>(wd.id) >= defs.weapons.size()) continue;
			WeaponRules& w = defs.weapons[wd.id];
			const auto& cp = wd.customParams;
			const std::string* pattern = Param(cp, "impact_pattern");
			const float aoe = wd.damages.damageAreaOfEffect;
			const float d0 = wd.damages.Get(0);
			w.aoe = aoe;
			w.radius = aoe / 2;   // KT1 lint: allow number-label cmb_damage: (damageAreaOfEffect) / 2
			w.dotTime = Number(cp, "dot_time", 0);
			w.dotPulses = Number(cp, "dot_pulses", 0);
			if (Param(cp, "scan_interval") != nullptr) {                                 // cmb_damage's WD
				w.rules = true;
				ruled += 1;
				const std::string* ff = Param(cp, "friendly_fire");
				const std::string* self = Param(cp, "self_damage");
				w.friendlyFire = ff != nullptr && *ff == "1";
				w.selfDamage = self != nullptr && *self == "1";
				w.initial = Number(cp, "initial_damage", 0);
				w.patternDot = pattern != nullptr && *pattern == "incendiary";
				w.damage = d0;
			}
			if (pattern != nullptr) {                                                     // cmb_impact_patterns' WD and SPLIT
				bool hasCount = false;
				const float count = Number(cp, "split_count", 0, &hasCount);
				if (*pattern == "split_on_water" && hasCount) {
					w.split = true;
					w.pattern = Pattern::SplitOnWater;
					w.splitCount = static_cast<int32_t>(std::floor(count));
					const std::string* weave = Param(cp, "split_weave");
					w.splitDecaying = weave != nullptr && *weave == "decaying";
					w.childWeaveMu = Number(cp, "split_child_weave", 0);
					w.childWeaveFrequency = Number(cp, "split_child_weave_frequency", 0);
					w.selfDestructS = Number(cp, "split_child_self_destruct", -1);
					splitDefs += 1;
				}
				if (*pattern == "incendiary" || *pattern == "two_stage") {
					w.pattern = *pattern == "incendiary" ? Pattern::Incendiary : Pattern::TwoStage;
					w.patternDamage = d0;
					w.hasHitEffect = Param(cp, "fx_hit") != nullptr;
				}
			}
		}
		armour.Build(config);
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		defs.units.assign(uds.size(), UnitRules{});
		blastDefs.units.assign(uds.size(), BlastDef{});
		world.blastType.assign(uds.size(), std::string());
		blastDefsCount = 0;
		if (!defs.units.empty()) defs.units[0].damageable = false;                     // no def: as damageable[nil] (C-DMG-2)
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			UnitRules& u = defs.units[id];
			const std::string* dmg = Param(ud.customParams, "cmb_damageable");
			const std::string* code = Param(ud.customParams, "eco_code");
			u.damageable = dmg == nullptr || *dmg != "0";
			u.profiled = code != nullptr;
			// REQ CMB-007 R1 (death_blast armourOf): cmb_armour_class, else armour_profile, else the default class
			const std::string* cls = Param(ud.customParams, "cmb_armour_class");
			if (cls == nullptr) cls = Param(ud.customParams, "armour_profile");
			u.armourClass = armour.ClassIndex(cls != nullptr ? *cls : config.default_armour_class);
			const BlastDefSource src = BlastSource(ud, code);
			blastDefs.units[id] = MakeBlastDef(src, config, armour);
			world.blastType[id] = BlastTypeName(src, config);
			if (blastDefs.units[id].present) blastDefsCount += 1;
			if (code == nullptr) continue;
			bool splash = false;
			for (const SplashCode& s : config.splash_codes) splash = splash || s.code == *code;
			const WeaponDef* first = ud.weapons[0].def;
			if (!splash || first == nullptr || static_cast<size_t>(first->id) >= defs.weapons.size()) continue;
			WeaponRules& w = defs.weapons[first->id];
			if (w.rules && w.radius > 0) {
				w.splashRadiusMu = w.aoe / config.elmos_per_mu;
				splashDefs += 1;
			}
		}
	}

	// spc_death.lua ForDef's inputs, and death_blast's isAir and fall
	static BlastDefSource BlastSource(const UnitDef& ud, const std::string* code) {
		const auto& cp = ud.customParams;
		BlastDefSource s;
		if (code != nullptr) s.code = *code;
		if (const std::string* p = Param(cp, "spc_death_blast")) s.deathBlast = p->empty() ? std::string(" ") : *p;   // "": ForDef's no blast (Split fails), not the roster's
		if (const std::string* p = Param(cp, "spc_death_blast2")) s.deathBlast2 = *p;
		const std::string* crash = Param(cp, "spc_death_crash");
		const std::string* command = Param(cp, "command_unit");
		const std::string* mode = Param(cp, "eco_mode");
		s.deathCrash = crash != nullptr && *crash == "1";
		s.command = command != nullptr && *command == "1";
		bool hasTier = false;
		const float tier = Number(cp, "eco_tier", 0, &hasTier);
		s.tier = (hasTier && tier == std::floor(tier)) ? static_cast<int32_t>(tier) : NONE;   // tonumber(...) == GIANT_TIER
		s.mobile = ud.canmove;
		s.canFly = ud.canfly;
		s.aircraft = mode != nullptr && *mode == "aircraft";
		s.shield = ud.shieldWeaponDef != nullptr;
		s.fallGravity = Number(cp, "supcom_air_fall_gravity", 0);
		s.mass = ud.cost.metal;
		return s;
	}

	BlastContext Bx() const { return BlastContext{defs, blastDefs, armour, blastParams}; }

	int32_t Crashing(int32_t unit) const {
		const Core::DenseIndex::Slot s = blast.marked.SlotOf(unit);
		return s != Core::DenseIndex::NONE ? blast.crashingSince[s] : NONE;
	}

	// REQ SPC-014, CMB-008 R5: a unit's death, as death_blast's UnitDestroyed
	void Died(const CUnit* u, int weaponDefID) {
		const int32_t def = u->unitDef != nullptr ? u->unitDef->id : NONE;
		world.deadDef[u->id] = def;
		const BlastDef* e = blastDefs.Unit(def);
		// GG.RemoveWithoutBlast: read where the Lua reads it (a death blast, not falling), cleared by the bridge in on mode
		if (e != nullptr && e->present && !blast.falling.Contains(u->id) && world.NoBlastMark(u->id, Check::MayWrite()))
			MarkNoBlast(blast, u->id);
		UnitDeath d;
		d.unit = u->id;
		d.unitDef = def;
		d.team = u->team;
		d.weaponDef = weaponDefID;
		d.removal = Removal(weaponDefID);
		d.aircraftCrashed = weaponDefID == -CSolidObject::DAMAGE_AIRCRAFT_CRASHED;
		BlastUnitDestroyed(blast, Bx(), d, gs->frameNum, world);
		Drain();
	}

	// REQ MOV-014 R1, SPC-014 R3: a hit, as death_blast's UnitDamaged
	void Damaged(const UnitDamage& d) {
		const bool before = Crashing(d.unit) != NONE;
		BlastUnitDamaged(blast, Bx(), d, gs->frameNum, world);
		if (check && !before && Crashing(d.unit) != NONE) Check::Native(NAME, "fall", d.unit, 0, 0, static_cast<float>(gs->frameNum));
		Drain();
	}

	// the blasts that went off since the last call: compared in check, to the blastLog hook when asked
	void Drain() {
		if (blast.log.empty()) return;
		std::vector<BlastRecord> done;
		done.swap(blast.log);
		for (const BlastRecord& b : done) {
			if (check) {
				Check::Value v;
				double sum = 0;                                                         // the Lua's number: a double
				for (const BlastVictim& h : b.hits) sum += h.amount;                    // first-hit order, as the Lua's answer
				v.v[0] = static_cast<float>(b.hits.size());
				v.v[1] = static_cast<float>(sum);
				v.count = 2;   // KT1 lint: allow number-label the two answers: units hit and their sum
				v.hasInput = true;
				Check::Native(NAME, "blast", b.unit, static_cast<int>(b.kind), 0, v);
			}
			if (world.luaLog) world.PushBlastLog(b);
		}
	}

	void Register() {
		AllowChain::AddPreDamage(NAME, 0, [this](const PreDamage& d, float& damage, float& impulseMult, Faked) {
			PreDamaged(d, damage, impulseMult);
		});
		SimHooks::AddExplosion(NAME, 0, [this](int wdID, const WeaponDef*, const CExplosionParams& p) {
			if (wdID < 0) return false;
			const float pos[3] = {p.pos.x, p.pos.y, p.pos.z};
			const int32_t attacker = p.owner != nullptr ? p.owner->id : NONE;
			SplashExplosion(state, defs, params, wdID, pos, attacker, world);          // cmb_damage (-10)
			PatternImpact(state, defs, params, wdID, pos, attacker, gs->frameNum);      // cmb_impact_patterns (-9)
			return false;
		});
		SimHooks::AddProjectileCreated(NAME, 0, [this](const CProjectile* p) {
			if (!p->weapon) return;
			const CWeaponProjectile* w = static_cast<const CWeaponProjectile*>(p);
			if (w->GetWeaponDef() == nullptr) return;
			if (spawning) { AdoptChild(state, p->id, w->GetWeaponDef()->id, gs->frameNum); return; }   // a child the Lua spawns (check)
			ProjectileCreated(state, defs, p->id, static_cast<int32_t>(p->GetOwnerID()), w->GetWeaponDef()->id);
		});
		SimHooks::AddProjectileDestroyed(NAME, 0, [this](const CProjectile* p) { ProjectileDestroyed(state, p->id); });
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int weaponDefID) {
			world.ClearBlocking(u->id);                                                // cmb_damage (-10)
			if (!driven) Died(u, weaponDefID);                                         // driven: death_blast calls BlastDied (0)
		});
		SimHooks::AddUnitDamaged(NAME, 0, [this](const CUnit* u, const CUnit* a, float, int, int, bool paralyzer) {
			if (driven) return;                                                        // death_blast calls BlastDamaged
			UnitDamage d;
			d.unit = u->id;
			d.unitDef = u->unitDef != nullptr ? u->unitDef->id : NONE;
			d.team = u->team;
			d.attacker = a != nullptr ? a->id : NONE;
			d.attackerTeam = a != nullptr ? a->team : NONE;
			d.paralyzer = paralyzer;
			Damaged(d);
		});
		Phases::Add(NAME, Phase::FrameStart, 0, MaskOf(EventType::UnitCreated), [this](const SimContext& c) {
			c.events.ForEachRaised([&](const Core::SimHost::Event& e) {               // death_blast UnitCreated: an earlier unit's marks
				if (e.type != EventType::UnitCreated) return;
				const CUnit* x = unitHandler.GetUnit(e.id);
				if (driven) return;                                                    // death_blast calls BlastCreated at the call-in
				if (x != nullptr && !x->isDead && x->unitDef != nullptr && x->unitDef->id == e.def) BlastUnitCreated(blast, e.id);   // killed meanwhile: its record stays for its death
			});
			if (driven) return;                                                        // the gadgets call Run
			Pass("dot", c.frame);
			Pass("patterns", c.frame);
			Pass("blasts", c.frame);
		});
	}

	// a pass of the step, at the Lua's place (cmb_damage -10: dot; cmb_impact_patterns -9: patterns; death_blast 0:
	// blasts); false: no such pass
	bool Pass(const std::string& pass, int32_t frame) {
		if (pass == "dot") { RunDotPulses(state, defs, frame, world); return true; }
		if (pass == "patterns") {
			RunSplits(state, defs, params, frame, world);
			RunPatternPulses(state, defs, frame, world);
			return true;
		}
		if (pass == "blasts") {                                                        // death_blast (0)
			RunBlasts(blast, Bx(), frame, world);
			Drain();
			return true;
		}
		return false;
	}

	// KT1 hot
	void PreDamaged(const PreDamage& d, float& damage, float& impulseMult) {
		Hit hit;
		hit.unit = d.unit->id;
		hit.unitDef = d.unit->unitDef != nullptr ? d.unit->unitDef->id : NONE;
		hit.unitTeam = d.unit->team;
		hit.attacker = d.attacker != nullptr ? d.attacker->id : NONE;
		hit.attackerTeam = d.attacker != nullptr ? d.attacker->team : NONE;
		hit.weaponDef = d.weaponDefID;
		hit.projectile = d.projectileID;
		hit.damage = damage;
		hit.paralyzer = d.paralyzer;
		const HitResult first = DamageRules(state, defs, params, hit, gs->frameNum, world);
		if (check && (first.rules & RULE_KILL) != 0) {                                 // the Lua answers the hit before max(damage, hp)
			const Core::DenseIndex::Slot s = state.hurt.SlotOf(hit.unit);
			if (s != Core::DenseIndex::NONE) Check::Native(NAME, "lastKill", hit.unit, 0, 0, state.lastKill[s].amount);
		}
		const HitResult r = PatternRules(state, defs, params, hit, first);
		damage = r.damage;
		impulseMult *= r.impulse;
	}

	// the running rule for a synced caller, else nullptr
	static DamageRule* Self(lua_State* L) {
		DamageRule* r = static_cast<DamageRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LHooks(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr || !lua_istable(L, 1)) return 0;
		LuaHooks& h = r->world.hooks;
		if (h.L != L) { h = LuaHooks{}; h.L = L; }                                    // a reloaded state: the old one is gone
		const std::pair<const char*, int*> keys[] = {{"flightAim", &h.flightAim}, {"flightWeave", &h.flightWeave}, {"hitEffect", &h.hitEffect}, {"dotTick", &h.dotTick},
			{"noBlast", &h.noBlast}, {"cargoNoBlast", &h.cargoNoBlast}, {"cargoFall", &h.cargoFall}, {"shieldBlast", &h.shieldBlast},
			{"shelter", &h.shelter}, {"credit", &h.credit}, {"crashTrail", &h.crashTrail}, {"crashBurst", &h.crashBurst},
			{"scorch", &h.scorch}, {"blastLog", &h.blastLog}};
		for (const auto& [key, ref] : keys) {
			lua_getfield(L, 1, key);
			if (lua_isfunction(L, -1)) *ref = luaL_ref(L, LUA_REGISTRYINDEX);
			else lua_pop(L, 1);
		}
		return 0;
	}

	// check mode: the Lua's own damage and spawns, as cmb_damage's inPulse / ownSplash and the patterns' inStage2 say
	static int LWithin(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr || !r->check) return 0;
		const std::string kind = luaL_checkstring(L, 1);
		const bool on = lua_toboolean(L, 2) != 0;
		if (kind == "dot") r->state.inDot = on;
		else if (kind == "splash") r->state.inSplash = on;
		else if (kind == "stage") r->state.inStage = on;
		else if (kind == "spawn") r->spawning = on;
		return 0;
	}

	static int LLastKill(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		const Core::DenseIndex::Slot s = r->state.hurt.SlotOf(luaL_checkint(L, 1));
		if (s == Core::DenseIndex::NONE || !r->state.lastKill[s].set) return 0;
		const KillRecord& k = r->state.lastKill[s];
		lua_pushnumber(L, k.amount);
		lua_pushnumber(L, k.before);
		lua_pushnumber(L, k.max);
		return 3;
	}

	static int LDrive(lua_State* L) {
		DamageRule* r = Self(L);
		if (r != nullptr) r->driven = true;
		return 0;
	}

	static int LRun(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr || !r->driven) return 0;
		const Check::Running run(NAME, r->check);
		if (!r->Pass(luaL_checkstring(L, 1), gs->frameNum)) luaL_error(L, "Spring.KT1.Damage.Run: no pass %s", lua_tostring(L, 1));
		return 0;
	}

	static int LSplits(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushnumber(L, r->state.splits);
		return 1;
	}

	static void PushOr(lua_State* L, bool set, float v) { if (set) lua_pushnumber(L, v); else lua_pushnil(L); }

	static int LBlastRecord(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		const BlastState& b = r->blast;
		const int unit = luaL_checkint(L, 1);
		if (!b.marked.InRange(unit)) return 0;
		const Core::DenseIndex::Slot s = b.marked.SlotOf(unit);
		if (s == Core::DenseIndex::NONE) return 0;
		const int32_t since = b.crashingSince[s];
		const CrashKill& k = b.crashKill[s];
		const CrashContact& c = b.crashContact[s];
		PushOr(L, since != NONE, static_cast<float>(since));
		PushOr(L, k.set, static_cast<float>(k.attacker));
		PushOr(L, k.set, static_cast<float>(k.team));
		PushOr(L, k.set, static_cast<float>(k.step));
		PushOr(L, c.set, static_cast<float>(c.step));
		PushOr(L, c.set, c.pos[0]);
		PushOr(L, c.set, c.pos[1]);
		PushOr(L, c.set, c.pos[2]);
		PushOr(L, c.set, static_cast<float>(c.from));
		return 9;   // KT1 lint: allow number-label the results pushed above
	}

	// death_blast's call-ins, at its place (driven): the unit is the engine's, in the call-in
	static CUnit* CallInUnit(lua_State* L, DamageRule*& r) {
		r = Self(L);
		if (r == nullptr || !r->driven) return nullptr;
		return unitHandler.GetUnit(luaL_checkint(L, 1));
	}
	static int LBlastCreated(lua_State* L) {
		DamageRule* r = nullptr;
		const CUnit* u = CallInUnit(L, r);
		if (u == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		BlastUnitCreated(r->blast, u->id);
		return 0;
	}
	static int LBlastDamaged(lua_State* L) {
		DamageRule* r = nullptr;
		const CUnit* u = CallInUnit(L, r);
		if (u == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		UnitDamage d;
		d.unit = u->id;
		d.unitDef = u->unitDef != nullptr ? u->unitDef->id : NONE;
		d.team = u->team;
		d.attacker = lua_isnumber(L, 2) ? lua_toint(L, 2) : NONE;
		d.attackerTeam = lua_isnumber(L, 3) ? lua_toint(L, 3) : NONE;   // KT1 lint: allow number-label the Lua arguments
		d.paralyzer = lua_toboolean(L, 4) != 0;   // KT1 lint: allow number-label the Lua arguments
		r->Damaged(d);
		return 0;
	}
	static int LBlastDied(lua_State* L) {
		DamageRule* r = nullptr;
		const CUnit* u = CallInUnit(L, r);
		if (u == nullptr) return 0;
		const Check::Running run(NAME, r->check);
		r->Died(u, lua_isnumber(L, 2) ? lua_toint(L, 2) : NONE);
		return 0;
	}

	static int LBlastWork(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushnumber(L, r->blast.work);
		return 1;
	}

	static int LBlastLog(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		r->world.luaLog = lua_toboolean(L, 1) != 0;
		r->blast.keepLog = r->check || r->world.luaLog;
		return 0;
	}

	DamageConfig config;
	DamageParams params;
	DamageDefs defs;
	DamageState state;
	ArmourTable armour;
	BlastDefs blastDefs;
	BlastParams blastParams;
	BlastState blast;
	int blastDefsCount = 0;
	EngineWorld world;
	bool check = false;
	bool driven = false;                       // the gadgets call Run at their places (Drive)
	bool spawning = false;
	int ruled = 0, splitDefs = 0, splashDefs = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Damage, 4100, DamageRule)

} // namespace KT1
