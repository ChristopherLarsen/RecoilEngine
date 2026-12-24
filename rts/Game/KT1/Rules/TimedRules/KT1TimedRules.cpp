/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: TimedRules (version 1). Stun on impact (REQ CMB-023), energy-charged weapons (ECO-018), crushing
// (CMB-017), footfall damage (CMB-017 v2, SPC-014 R4) and tread crushing (CMB-017 v3), the per-unit timer walks
// of cmb_stun.lua, cmb_charge.lua and cmb_crush.lua, on one DueWheel.
//
// Replaces:   cmb_stun; cmb_charge; cmb_crush (each stands down when this is on: Spring.KT1.Mode("TimedRules") == "on")
// Switch:     mod option kt1_timedrules = 0 / 1; unset: the family's kt1_fam_combat
// Config:     gamedata/kt1/timedrules.lua (the stun roster and the fixtures), or data/kt1/timedrules.json
// Hooks:      SimHooks Explosion (StunExplosion, inside the call as cmb_stun's), UnitDestroyed (each gadget's)
// Phase:      FrameStart: new units from the events, then RunDue, RunCrush, RunFootfall, RunTreadCrush, RunCharges: the gadgets' GameFrame order
//             (layer 0, by name: "Combat stun", "Crushing", "Weapon charge"; C-TMR-1, C-TMR-2)
// Lua (synced handles only): Spring.KT1.TimedRules.ChargeFire, ChargeWind, ChargeGrant, Stunned, SetStunEnabled,
//   Hooks({ energyRequest = fn(teamID, want, unitID, weapon), look = fn(kind, unitID, weapon, progress) }), Debug.StunEnd, Debug.StunLog, Debug.Charge,
//   Debug.SetCharge, Debug.KeepShots, Debug.Shots (TimedRulesBridge.h)
// Save:       Persist::Saved (Core/TimedRules/TimedSave.h): the rows' state, and what the glue Lua handed once (Drive, the
//             Hooks refs). Rebuilt at Start, not saved: the config, the defs and params, the row ids and effects.
// Doc:        game-build docs/engine/rules/timedrules.md

#include "TimedRulesApi.h"
#include "TimedRulesLuaRef.h"

#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/TimedRules/TimedRule.h"
#include "Game/KT1/Core/TimedRules/TimedSave.h"
#include "Game/KT1/Core/TimedRules/TimedState.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/GameHelper.h"
#include "Lua/LuaHandle.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileTypes.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include "Game/KT1/Rules/Common/PortLeavesTest.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace KT1 {
namespace {

using namespace Core::TimedRules;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;

constexpr const char* NAME = "TimedRules";
constexpr const char* STUN_PARAM = "stun_enabled";
constexpr float ROUND = 0.5f;               // DESIGN: seconds to steps rounds half up (cmb_stun: floor(s * FPS + 0.5))

float Number(const spring::unordered_map<std::string, std::string>& cp, const char* key, float fallback) {
	const auto it = cp.find(key);
	if (it == cp.end()) return fallback;
	const char* s = it->second.c_str();
	char* end = nullptr;
	const float v = std::strtof(s, &end);
	while (end != s && std::isspace(static_cast<unsigned char>(*end))) ++end;
	return (end == s || *end != '\0') ? fallback : v;                    // tonumber: the whole string, else nil
}
bool Is(const spring::unordered_map<std::string, std::string>& cp, const char* key, const char* value) {
	const auto it = cp.find(key);
	return it != cp.end() && it->second == value;
}

class EngineWorld final : public TimedWorld {
public:
	lua_State* L = nullptr;                 // the synced Lua that registered energyRequest
	uint8_t handle = 0;                     // which one (LuaHandleOf), for a save
	int energyRequest = LUA_NOREF;
	int look = LUA_NOREF;

	static CUnit* U(int32_t id) { return id >= 0 ? unitHandler.GetUnit(id) : nullptr; }

	bool ValidUnit(int32_t u) override { return U(u) != nullptr; }
	bool CanStartPulse(int32_t u) override {
		const CUnit* x = U(u);
		const auto* b = dynamic_cast<const CBuilder*>(x);   // V19: the stun pulse is a fitted weapon, off while its unit works
		return x != nullptr && !x->beingBuilt && !x->IsStunned() && (b == nullptr || b->kt1WorkOff == 0)
			&& x->fireState > FIRESTATE_HOLDFIRE   // PARITY:faf-re CFireWeaponTask.cpp:242: an ordinary weapon, still on hold fire
			&& Doors::ParamOf(*x, "cmd_arriving", 0.0f) == 0.0f;
	}
	bool DeadUnit(int32_t u) override { const CUnit* x = U(u); return x != nullptr && x->isDead; }
	int32_t UnitTeam(int32_t u) override { const CUnit* x = U(u); return x != nullptr ? x->team : NONE; }
	int32_t UnitDef(int32_t u) override { const CUnit* x = U(u); return (x != nullptr && x->unitDef != nullptr) ? x->unitDef->id : NONE; }
	bool Allied(int32_t a, int32_t b) override { return teamHandler.AlliedTeams(a, b); }
	bool Neutral(int32_t u) override { const CUnit* x = U(u); return x != nullptr && x->IsNeutral(); }
	bool Health(int32_t u, float& h, float& m) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		h = x->health; m = x->maxHealth;
		return true;
	}
	bool Position(int32_t u, float (&p)[3]) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		p[0] = x->pos.x; p[1] = x->pos.y; p[2] = x->pos.z;
		return true;
	}
	bool MidPosition(int32_t u, float (&p)[3]) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		p[0] = x->midPos.x; p[1] = x->midPos.y; p[2] = x->midPos.z;
		return true;
	}
	bool Velocity(int32_t u, float (&v)[3]) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		v[0] = x->speed.x; v[1] = x->speed.y; v[2] = x->speed.z;
		return true;
	}
	float Radius(int32_t u) override { const CUnit* x = U(u); return x != nullptr ? x->radius : 0.0f; }
	// cmb_stun InAir: the supcom layer where the move type gives one, else a flying aircraft
	bool InAirLayer(int32_t u) override {
		const CUnit* x = U(u);
		if (x == nullptr || x->moveType == nullptr) return false;
		if (const auto* sc = dynamic_cast<const CSupComGroundMoveType*>(x->moveType)) return std::strcmp(sc->GetLayerName(), "air") == 0;
		if (const auto* air = dynamic_cast<const AAirMoveType*>(x->moveType)) return air->aircraftState != AAirMoveType::AIRCRAFT_LANDED;
		return false;
	}
	// the model's own ground points, foot_1.. of a walker or wheel_1.. of a tracked giant, looked up once per model
	const std::vector<int>& FootPieces(const CUnit& x) {
		const auto [it, fresh] = footPieces.try_emplace(x.model);
		if (fresh && x.model != nullptr) {
			for (const char* kind : {"foot_", "wheel_"}) {
				for (int i = 1; it->second.size() < static_cast<size_t>(FOOTFALLS); ++i) {
					const size_t piece = x.model->FindPieceOffset(kind + std::to_string(i));
					if (piece == size_t(-1)) break;
					it->second.push_back(static_cast<int>(piece));
				}
				if (!it->second.empty()) break;
			}
		}
		return it->second;
	}
	std::map<const S3DModel*, std::vector<int>> footPieces;   // looked up only, never walked: the order of pointers does not matter

	bool OnSeabed(int32_t u) override {
		const CUnit* x = U(u);
		const auto* sc = x != nullptr ? dynamic_cast<const CSupComGroundMoveType*>(x->moveType) : nullptr;
		return sc != nullptr && sc->OnSeabed();
	}
	int32_t FootPoints(int32_t u) override {
		const CUnit* x = U(u);
		return x != nullptr ? static_cast<int32_t>(FootPieces(*x).size()) : 0;
	}
	bool FootPoint(int32_t u, int32_t i, float (&p)[3]) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		const std::vector<int>& pieces = FootPieces(*x);
		if (i < 0 || static_cast<size_t>(i) >= pieces.size()) return false;
		const float3 at = x->GetObjectSpacePos(x->localModel.GetRawPiecePos(pieces[static_cast<size_t>(i)]));
		p[0] = at.x; p[1] = CGround::GetHeightReal(at.x, at.z); p[2] = at.z;
		return true;
	}
	bool HasOrder(int32_t u) override {
		const CUnit* x = U(u);
		if (x == nullptr || x->commandAI == nullptr) return false;
		const CFactoryCAI* f = dynamic_cast<const CFactoryCAI*>(x->commandAI);   // Spring.GetUnitCommands: a factory's queue
		return !(f != nullptr ? f->newUnitCommands : x->commandAI->commandQue).empty();
	}
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		const float3 c(p[0], p[1], p[2]);
		Query(p[0], p[2], r, true);
		for (const CUnit* x : scratch) if (!Fakes::Is(x) && x->midPos.SqDistance(c) <= r * r) out.push_back(x->id);
	}
	void UnitsInCylinder(float px, float pz, float r, std::vector<int32_t>& out) override {
		Query(px, pz, r);
		for (const CUnit* x : scratch) if (!Fakes::Is(x) && x->pos.SqDistance2D(float3(px, 0.0f, pz)) <= r * r) out.push_back(x->id);   // base XZ, not midPos: the core rechecks the base Position, and the centre's height must not pre-filter a victim out
	}
	// Spring.SetUnitHealth(u, { paralyze = damage })
	void SetParalyze(int32_t u, float damage) override {
		CUnit* x = U(u);
		if (x == nullptr) return;
		const float ref = modInfo.paralyzeOnMaxHealth ? x->maxHealth : x->health;
		x->paralyzeDamage = std::max(0.0f, damage);   // KT1 lint: allow direct-write as Spring.SetUnitHealth paralyze
		const CUnit* carrier = x->GetTransporter();
		const bool stunned = StunState(x->paralyzeDamage, ref, carrier && carrier->unitDef->IsTransportUnit(),
			carrier && carrier->unitDef->isFirePlatform, x->unitDef->kt1FireFromTransport);
		if (x->IsStunned() != stunned) x->SetStunned(stunned);   // KT1 lint: allow direct-write on timed stun edges
	}
	// Spring.DestroyUnit(u, false, false, attacker)
	void Destroy(int32_t u, int32_t attacker) override {
		CUnit* x = U(u);
		if (x == nullptr) return;
		x->ForcedKillUnit(U(attacker), false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write a call-in-free phase write
	}
	// Spring.AddUnitDamage(u, damage, 0, attacker), through Doors::Damage (the normal shield/pre-damage path);
	// the core has already taken the armour off the amount
	void DamageUnit(int32_t u, float damage, int32_t attacker) override {
		CUnit* x = U(u);
		if (x != nullptr) Doors::Damage(*x, damage, U(attacker));
	}
	void UnitsInBlast(const float (&p)[3], float r, std::vector<int32_t>& out) override { out = Doors::InBlast(p[0], p[1], p[2], r).units; }
	// wrecks and other non-plant features (CMB-017); plants keep their own contact rule
	void DamageFeaturesInBlast(const float (&p)[3], float r, float damage, int32_t attacker) override {
		if (!(damage > 0) || !(r > 0)) return;
		for (const int32_t id : Doors::InBlast(p[0], p[1], p[2], r).features) {
			CFeature* f = featureHandler.GetFeature(id);
			if (f == nullptr || f->def == nullptr || f->def->customParams.find("prop_class") != f->def->customParams.end()) continue;
			f->DoDamage(DamageArray(damage), ZeroVector, U(attacker), -1, -1);
		}
	}
	float PulseReach(int32_t u) override {
		const CUnit* x = U(u);
		return x != nullptr && !x->weapons.empty() ? x->weapons[0]->range : 0.0f;
	}
	bool DamageActive() override { return Damage::Active(); }
	float ArmourMult(int32_t unitDef, const char* damageType) override { return Damage::ArmourMult(unitDef, damageType); }   // only reached while DamageActive: while the Damage rule is off DamageApi answers the neutral 1.0, and RunFootfall/RunTreadCrush stand down instead of using it
	bool StunParam(int32_t u) override {
		const CUnit* x = U(u);
		if (x == nullptr) return false;
		const auto it = x->modParams.find(STUN_PARAM);
		if (it == x->modParams.end()) return false;
		const float* v = std::get_if<float>(&it->second.value);
		return v != nullptr && *v == 1.0f;
	}
	// Spring.SetUnitRulesParam(u, "stun_enabled", on and 1 or 0)
	void WriteStunParam(int32_t u, bool on) override {
		CUnit* x = U(u);
		if (x == nullptr) return;
		const bool fresh = x->modParams.find(STUN_PARAM) == x->modParams.end();
		LuaRulesParams::Param& p = x->modParams[STUN_PARAM];
		if (fresh) p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;           // a new param's default; an old one keeps its los
		p.value.emplace<float>(on ? 1.0f : 0.0f);
	}
	// GG.Eco.Request(team, 0, want, callback), through the glue's energyRequest hook
	void RequestEnergy(int32_t team, float want, int32_t unit, int32_t weapon) override {
		if (EcoFrameApi::Active()) return EcoFrameApi::RequestCharge(team, want, unit, weapon);
		if (L == nullptr || energyRequest == LUA_NOREF) return;
		lua_rawgeti(L, LUA_REGISTRYINDEX, energyRequest);
		lua_pushnumber(L, team); lua_pushnumber(L, want); lua_pushnumber(L, unit); lua_pushnumber(L, weapon);
		if (lua_pcall(L, 4, 0, 0) != 0) {   // KT1 lint: allow number-label the Lua arguments pushed
			LOG_L(L_ERROR, "[KT1] TimedRules: energyRequest failed: %s", lua_tostring(L, -1));
			lua_pop(L, 1);
		}
	}
	float ChargeEnergy(int32_t u) override { const CUnit* x = U(u); return x != nullptr ? x->kt1WeaponEnergy : 1.0f; }
	float ChargeSpeed(int32_t u) override { const CUnit* x = U(u); return x != nullptr ? x->reloadSpeed : 1.0f; }
	// PARITY: lua sim/weapons/DefaultBeamWeapon.lua EconomySupportsBeam: the store and the income a second. The KT1 economy keeps
	// its own income (DS-000215): it never fills CTeam::resPrevIncome.
	bool EnergyCarries(int32_t team, float cost, float drain) override {
		const CTeam* t = teamHandler.IsValidTeam(team) ? teamHandler.Team(team) : nullptr;
		if (t == nullptr) return true;
		return EconomyCarries(t->res.energy, cost, drain, [&] {
			return Economy::Active() ? Economy::Income(Doors::Now(), team, Core::Economy::ENERGY) : t->resPrevIncome.energy;
		});
	}
	void Show(const ChargeProgress& e) override { DisplayEvents::Send(e); Look("chg", e.unit, e.weapon, e.progress, true); }
	void Show(const ChargeFired& e) override { DisplayEvents::Send(e); Look("chg_fire", e.unit, e.weapon, 0.0f, false); }
	// the glue's look hook: SendToUnsynced(kind, unit, weapon[, progress]) as cmb_charge's Tell (UnitFx's OnCharge is a stub)
	void Look(const char* kind, int32_t u, int32_t n, float progress, bool withProgress) {
		if (L == nullptr || look == LUA_NOREF) return;
		lua_rawgeti(L, LUA_REGISTRYINDEX, look);
		lua_pushstring(L, kind); lua_pushnumber(L, u); lua_pushnumber(L, n);
		if (withProgress) lua_pushnumber(L, progress); else lua_pushnil(L);
		if (lua_pcall(L, 4, 0, 0) != 0) {   // KT1 lint: allow number-label the Lua arguments pushed
			LOG_L(L_ERROR, "[KT1] TimedRules: look failed: %s", lua_tostring(L, -1));
			lua_pop(L, 1);
		}
	}

private:
	void Query(float x, float z, float r, bool byMid = false) {
		QuadFieldQuery q;
		const float3 mins(x - r, 0.0f, z - r), maxs(x + r, 0.0f, z + r);
		if (byMid) quadField.GetUnitsExactMid(q, mins, maxs);   // DS-000146
		else quadField.GetUnitsExact(q, mins, maxs);
		scratch.assign(q.units->begin(), q.units->end());
	}
	std::vector<CUnit*> scratch;
};

// test only (port leaf 13-101): four units around a death at the origin; 1 an enemy in reach, 2 an ally in reach, 3 an enemy
// out of reach, 4 an enemy in the air; every unit of def 1, team 0 the dying unit's
class DeathStunWorld : public TimedWorld {
public:
	static constexpr int32_t COUNT = 4;
	float at[COUNT + 1][3] = {{0, 0, 0}, {50, 0, 0}, {50, 0, 0}, {500, 0, 0}, {50, 0, 0}};
	int32_t team[COUNT + 1] = {0, 1, 0, 1, 1};
	bool air[COUNT + 1] = {false, false, false, false, true};
	static bool In(int32_t u) { return u >= 1 && u <= COUNT; }
	bool ValidUnit(int32_t u) override { return In(u); }
	bool DeadUnit(int32_t) override { return false; }
	int32_t UnitTeam(int32_t u) override { return In(u) ? team[u] : NONE; }
	int32_t UnitDef(int32_t u) override { return In(u) ? 1 : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Neutral(int32_t) override { return false; }
	bool Health(int32_t u, float& h, float& m) override { h = m = 100; return In(u); }
	bool Position(int32_t u, float (&p)[3]) override { return MidPosition(u, p); }
	bool MidPosition(int32_t u, float (&p)[3]) override {
		if (!In(u)) return false;
		p[0] = at[u][0]; p[1] = at[u][1]; p[2] = at[u][2];
		return true;
	}
	bool Velocity(int32_t, float (&v)[3]) override { v[0] = v[1] = v[2] = 0; return true; }
	float Radius(int32_t) override { return 10; }
	bool InAirLayer(int32_t u) override { return In(u) && air[u]; }
	bool HasOrder(int32_t) override { return false; }
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {
		for (int32_t u = 1; u <= COUNT; ++u) {
			const float dx = at[u][0] - p[0], dy = at[u][1] - p[1], dz = at[u][2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(u);
		}
	}
	void UnitsInCylinder(float, float, float, std::vector<int32_t>&) override {}
	void SetParalyze(int32_t, float) override {}
	void Destroy(int32_t, int32_t) override {}
	void DamageUnit(int32_t, float, int32_t) override {}
	bool DamageActive() override { return false; }
	float ArmourMult(int32_t, const char*) override { return 1.0f; }
	bool StunParam(int32_t) override { return false; }
	void WriteStunParam(int32_t, bool) override {}
	void RequestEnergy(int32_t, float, int32_t, int32_t) override {}
	void Show(const ChargeProgress&) override {}
	void Show(const ChargeFired&) override {}
};

constexpr const char* STUN_PASS = "Combat stun";
constexpr const char* CRUSH_PASS = "Crushing";

class TimedRulesRule : public Rule, public TimedRules::Detail::Answers {
public:
	// the last three: on by default (yes, the flip: proven 2026-11-28), honours the check-mode contract (no), sees intel's fakes (no)
	// H07: cmb_stun's and cmb_crush's places (the gadgets' names)
	void LuaPasses(std::vector<LuaPass>& out) const override { out.push_back({STUN_PASS, 0, {}}); out.push_back({CRUSH_PASS, 0, {}}); }
	bool Driven() const { return driven || EcoFrameApi::Active(); }
	void ChargePass() { if (Enabled()) RunCharges(state, Cx(), gs->frameNum, world); }
	void Granted(int32_t unit, int32_t weapon, float want, float share) { if (Enabled()) ChargeGrant(state, Cx(), unit, weapon, want, share, gs->frameNum); }
	void RunPass(const std::string& name, int) override {
		if (!Driven()) return;
		const TimedContext cx = Cx();
		if (name == STUN_PASS) RunDue(state, cx, gs->frameNum, world);
		else if (name == CRUSH_PASS) { RunCrush(state, cx, gs->frameNum, world); RunFootfall(state, cx, gs->frameNum, world); RunTreadCrush(state, cx, gs->frameNum, world); RunPulses(state, cx, gs->frameNum, world); }
	}
	TimedRulesRule() : Rule({NAME, 1, true, "cmb_stun; cmb_charge; cmb_crush", true, false, false, Core::Registry::Persist::Saved}) {}

	// TimedRulesApi.h (the native unit scripts), given in Start
	bool Live() const override { return Enabled(); }

	// test only (mod option kt1_portleavestest): a death stun (13-101) reaches the enemy in its radius and no ally, no unit
	// beyond it and no unit in the air; the game's defs give at least one unit a death stun
	void GameFrame(int frame) override {
		if (portLeavesDone || frame <= 0 || gs->frameNum <= 0) return;
		portLeavesDone = true;
		if (!PortLeaves::Wanted("13-101")) return;
		TimedDefs d;
		d.units.resize(2);
		StunEntry e;
		e.steps = 30;
		e.seconds = 1;
		e.radius = 100;
		d.units[0].deathStun.entries.push_back(e);
		const TimedRulesConfig c{};
		const TimedParams p = MakeTimedParams(c, GAME_SPEED);
		TimedState s;
		s.Init(64, c);
		DeathStunWorld w;
		const float pos[3] = {0, 0, 0};
		StunDeath(s, TimedContext{d, p}, 0, 0, pos, 10, w);
		const bool hits = Stunned(s, 1) && !Stunned(s, 2) && !Stunned(s, 3) && !Stunned(s, 4);
		int withStun = 0;
		for (const UnitTimed& u : defs.units) withStun += u.deathStun.entries.empty() ? 0 : 1;
		const bool ok = hits && withStun > 0;
		LOG("[PL13] 13-101 stun on death %s (stunned %d%d%d%d, %d defs with a death stun)", ok ? "ok" : "FAIL",
			Stunned(s, 1) ? 1 : 0, Stunned(s, 2) ? 1 : 0, Stunned(s, 3) ? 1 : 0, Stunned(s, 4) ? 1 : 0, withStun);
	}
	bool portLeavesDone = false;
	bool OnChargeFire(int32_t u, int32_t n) override { return ChargeFire(state, Cx(), u, n, gs->frameNum, world); }
	bool OnChargeReady(int32_t u, int32_t n) override { return ChargeReady(state, Cx(), u, n, gs->frameNum, world); }
	void OnChargeWind(int32_t u, int32_t n, float progress) override { ChargeWind(state, Cx(), u, n, progress, gs->frameNum, world); }
	void OnSetPulse(int32_t u, bool on) override { Core::TimedRules::SetPulse(state, u, on); }
	void OnSetStunEnabled(int32_t u, bool on) override { Core::TimedRules::SetStunEnabled(state, u, on, world); }

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void LoadConfig(const LuaTable& t) override {
		config.elmos_per_mu = t.GetFloat("elmos_per_mu", config.elmos_per_mu);
		config.crush_contact_pad = t.GetFloat("crush_contact_pad", config.crush_contact_pad);
		if (t.KeyExists("stuns")) {
			config.stuns.clear();
			const LuaTable list = t.SubTable("stuns");
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable s = list.SubTable(i);
				StunConfig c;
				c.unit_code = s.GetString("unit_code", "");
				c.weapon = s.GetInt("weapon", 1);
				c.weapon_name = s.GetString("weapon_name", "");
				c.needs_upgrade = s.GetBool("needs_upgrade", false);
				const LuaTable es = s.SubTable("entries");
				for (int j = 1; j <= es.GetLength(); ++j) {
					const LuaTable e = es.SubTable(j);
					c.entries.push_back({e.GetFloat("seconds", 0.0f), e.GetFloat("radius_mu", 0.0f), e.GetString("allowed", ""), e.GetString("excluded", "")});
				}
				config.stuns.push_back(c);
			}
		}
		if (t.KeyExists("extra_classes")) {
			config.extra_classes.clear();
			const LuaTable list = t.SubTable("extra_classes");
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable c = list.SubTable(i);
				config.extra_classes.push_back({c.GetString("code_part", ""), c.GetString("class_name", "")});
			}
		}
		if (t.KeyExists("footfalls")) {
			config.footfalls.clear();
			const LuaTable list = t.SubTable("footfalls");
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable f = list.SubTable(i);
				config.footfalls.push_back({f.GetString("unit_code", ""), f.GetFloat("amount", 0.0f), f.GetFloat("radius_mu", 0.0f), f.GetInt("feet", 2)});
			}
		}
		if (t.KeyExists("tread_crushes")) {
			config.treadCrushes.clear();
			const LuaTable list = t.SubTable("tread_crushes");
			for (int i = 1; i <= list.GetLength(); ++i) {
				const LuaTable f = list.SubTable(i);
				config.treadCrushes.push_back({f.GetString("unit_code", ""), f.GetFloat("amount", 0.0f), f.GetFloat("radius_mu", 0.0f), f.GetFloat("pulse_s", 0.0f)});
			}
		}
	}

	void Start() override {
		params = MakeTimedParams(config, GAME_SPEED);
		BuildDefs();
		state.Init(MAX_UNITS, config);
		Register();
		TimedRules::Detail::Provide(this);
		LOG("[KT1] %s: %d stun weapons, %d charged weapons, %d crusher defs, %d footfaller defs, %d tread crusher defs; mode=%s", NAME, stunDefs, chargeDefs, crusherDefs,
		    footfallerDefs, treadCrusherDefs, ModeName(SwitchMode()));
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "ChargeFire", LChargeFire);
		LuaPushRawNamedCFunc(L, "ChargeWind", LChargeWind);
		LuaPushRawNamedCFunc(L, "ChargeGrant", LChargeGrant);
		LuaPushRawNamedCFunc(L, "Stunned", LStunned);
		LuaPushRawNamedCFunc(L, "SetStunEnabled", LSetStunEnabled);
		LuaPushRawNamedCFunc(L, "Hooks", LHooks);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		lua_pushstring(L, "Debug");
		lua_newtable(L);
		LuaPushRawNamedCFunc(L, "StunEnd", LStunEnd);
		LuaPushRawNamedCFunc(L, "StunLog", LStunLog);
		LuaPushRawNamedCFunc(L, "Charge", LCharge);
		LuaPushRawNamedCFunc(L, "SetCharge", LSetCharge);
		LuaPushRawNamedCFunc(L, "KeepShots", LKeepShots);
		LuaPushRawNamedCFunc(L, "Shots", LShots);
		lua_rawset(L, -3);
	}

	// LUA-FREE H06 part 2 (Core/TimedRules/TimedSave.h). Load runs after Start: the defs, params, row ids and effects are
	// this run's, made from the same game files.
	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		TimedHooks h;
		h.driven = driven;
		h.handle = world.handle;
		h.energyRequest = world.energyRequest;
		h.look = world.look;
		SaveHooks(h, out);
		Core::TimedRules::Save(state, out);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		// nothing from before the load stays: a Drive or Hooks made since Start belongs to the Lua state the load replaced
		driven = false;
		world.L = nullptr;
		world.handle = 0;
		world.energyRequest = world.look = LUA_NOREF;
		if (version < Core::TimedRules::LEGACY_VERSION || version > SAVE_VERSION) return false;   // 3: before the stun pulse, 4: before the footfall and tread timers, 5: before a charge's energy and speed, 6: before the pulse's energy
		TimedHooks h;
		if (!LoadHooks(h, in)) return false;
		lua_State* L = nullptr;
		if (h.handle != 0 && (L = KT1::TimedRules::SyncedLua(h.handle)) == nullptr) return false;   // the Lua that made the refs is gone
		if (!Core::TimedRules::Load(state, Cx(), in, version)) return false;
		driven = h.driven;
		world.L = L;
		world.handle = h.handle;
		world.energyRequest = h.energyRequest;
		world.look = h.look;
		return true;
	}

private:
	int32_t ClassId(const std::string& name) {
		for (size_t i = 0; i < defs.classNames.size(); ++i) if (defs.classNames[i] == name) return static_cast<int32_t>(i);
		defs.classNames.push_back(name);
		return static_cast<int32_t>(defs.classNames.size()) - 1;
	}
	std::vector<int32_t> Classes(const std::string& list) {
		std::vector<int32_t> out;
		size_t at = 0;
		while (at <= list.size()) {
			const size_t comma = list.find(',', at);
			const std::string word = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
			if (!word.empty()) out.push_back(ClassId(word));
			if (comma == std::string::npos) break;
			at = comma + 1;
		}
		return out;
	}
	WeaponStun Stun(const StunConfig& c) {
		WeaponStun w;
		w.needsUpgrade = c.needs_upgrade;
		for (const StunEntryConfig& e : c.entries) {
			StunEntry s;
			s.seconds = e.seconds;
			s.steps = static_cast<int32_t>(std::floor(e.seconds * static_cast<float>(GAME_SPEED) + ROUND));
			s.radius = e.radius_mu * config.elmos_per_mu;
			s.allow = Classes(e.allowed);
			s.deny = Classes(e.excluded);
			w.entries.push_back(s);
		}
		return w;
	}

	void BuildDefs() {
		const auto& wds = weaponDefHandler->GetWeaponDefsVec();
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		defs = {};
		defs.stuns.assign(wds.size(), WeaponStun{});
		defs.charges.assign(wds.size(), ChargeSpec{});
		defs.units.assign(uds.size(), UnitTimed{});
		stunDefs = chargeDefs = crusherDefs = footfallerDefs = treadCrusherDefs = 0;
		// cmb_stun: the fixtures by weapon name first, then the roster by unit code and weapon number (it overwrites)
		for (const StunConfig& c : config.stuns) {
			if (!c.unit_code.empty() || c.weapon_name.empty()) continue;
			for (const WeaponDef& wd : wds) if (wd.name == c.weapon_name && !c.entries.empty()) defs.stuns[wd.id] = Stun(c);
		}
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			const auto& cp = ud.customParams;
			UnitTimed& u = defs.units[id];
			const auto code = cp.find("eco_code");
			const std::string eco = code != cp.end() ? code->second : std::string();
			for (const StunConfig& c : config.stuns) {
				if (c.unit_code.empty() || c.unit_code != eco || c.entries.empty()) continue;
				if (c.weapon == 0) { u.deathStun = Stun(c); continue; }   // port 13-101: weapon 0 is the unit's death
				if (c.weapon < 1 || c.weapon > MAX_UNIT_WEAPONS) {
					LOG_L(L_WARNING, "[KT1] %s: stun on %s weapon %d is past the rule's %d weapons: not run", NAME, ud.name.c_str(), c.weapon, MAX_UNIT_WEAPONS);
					continue;
				}
				const WeaponDef* wd = ud.weapons[c.weapon - 1].def;
				if (wd != nullptr) defs.stuns[wd->id] = Stun(c);
			}
			const auto tc = cp.find("target_classes");
			if (tc != cp.end()) u.classes = Classes(tc->second);
			for (const ClassByCode& x : config.extra_classes)
				if (!x.code_part.empty() && eco.find(x.code_part) != std::string::npos) u.classes.push_back(ClassId(x.class_name));
			for (int32_t n = 0; n < MAX_UNIT_WEAPONS && n < static_cast<int32_t>(ud.weapons.size()); ++n)
				u.weapons[n] = ud.weapons[n].def != nullptr ? ud.weapons[n].def->id : 0;
			for (size_t n = MAX_UNIT_WEAPONS; n < ud.weapons.size(); ++n)
				if (ud.weapons[n].def != nullptr && Number(ud.weapons[n].def->customParams, "shot_cost_energy", 0) > 0)
					LOG_L(L_WARNING, "[KT1] %s: charged weapon %d of %s is past the rule's %d weapons: not run", NAME, static_cast<int>(n + 1), ud.name.c_str(), MAX_UNIT_WEAPONS);
			u.pulseImmune = ud.canfly || Is(cp, "armour_class", "command");   // PARITY:G0-CMD 13-094: deputies are stunned, commanders and landed aircraft are not
			u.crusher = Is(cp, "crushes", "1");
			u.crushable = Is(cp, "crushable", "1");
			crusherDefs += u.crusher ? 1 : 0;
			const bool roster = Is(cp, "gen_roster", "1");
			for (const FootfallConfig& fc : config.footfalls) {
				if (!fc.Matches(eco, roster) || fc.amount <= 0 || fc.radius_mu <= 0) continue;
				u.footfallAmount = fc.amount;
				u.footfallRadiusElmos = fc.radius_mu * config.elmos_per_mu;
				u.footfallStepElmos = (fc.cycle_mu > 0 ? fc.cycle_mu * config.elmos_per_mu : u.footfallRadiusElmos * 2.0f) / static_cast<float>(fc.feet > 0 ? fc.feet : 2);
			}
			footfallerDefs += u.footfallAmount > 0 ? 1 : 0;
			for (const TreadCrushConfig& tc : config.treadCrushes) {
				if (!tc.Matches(eco, roster) || tc.amount <= 0 || tc.radius_mu <= 0) continue;
				u.treadAmount = tc.amount;
				u.treadRadiusElmos = tc.radius_mu * config.elmos_per_mu;
				const float pulse = tc.pulse_s > 0 ? tc.pulse_s : 3.15f;   // DESIGN: the original's missing-pulse default, on the x1.05 pattern
				u.treadPulseSteps = std::max<int32_t>(1, static_cast<int32_t>(std::floor(pulse * static_cast<float>(GAME_SPEED) + ROUND)));
			}
			treadCrusherDefs += u.treadAmount > 0 ? 1 : 0;
		}
		for (const WeaponDef& wd : wds) {
			if (!defs.stuns[wd.id].entries.empty()) stunDefs += 1;   // death stuns are counted with the units
			const float cost = Number(wd.customParams, "shot_cost_energy", 0);
			if (cost <= 0) continue;
			float drain = Number(wd.customParams, "drain_energy", -1);
			if (drain <= 0) drain = cost / std::max(wd.reload, 1.0f / static_cast<float>(GAME_SPEED));   // PLACEHOLDER cmb_charge (no drain_energy)
			defs.charges[wd.id] = {cost, drain, Number(wd.customParams, "charge_first_shot_free", 0) > 0, wd.type == "BeamLaser"};   // every beam: a big one (largeBeamLaser, the satellite's) has a projectile type of its own
			chargeDefs += 1;
		}
		ClassId("anything");                   // "anything" and "any" pass every unit (cmb_stun Passes)
		defs.pulse = {};                       // PARITY:G0-CMD 13-094: the stun pulse takes mobile units but giants (UnitTimed::pulseImmune: nor commanders and aircraft)
		defs.pulse.allow = {ClassId("roamer")};
		defs.pulse.deny = {ClassId("megaunit")};
	}

	TimedContext Cx() const { return {defs, params}; }

	void Register() {
		SimHooks::AddExplosion(NAME, 0, [this](int wdID, const WeaponDef*, const CExplosionParams& p) {
			if (wdID < 0) return false;
			const float pos[3] = {p.pos.x, p.pos.y, p.pos.z};
			StunExplosion(state, Cx(), wdID, pos, p.owner != nullptr ? p.owner->id : NONE, gs->frameNum, world);
			return false;
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			const int32_t def = u->unitDef != nullptr ? u->unitDef->id : NONE;
			if (def >= 0 && def < static_cast<int32_t>(defs.units.size()) && !defs.units[def].deathStun.entries.empty()
				// PARITY: XRL0302_script.lua:155-156: a bomb killed in the making stuns nobody. URL0303_Script.lua:26-51 has no such rule
				&& !(u->beingBuilt && u->unitDef->canKamikaze)) {
				const float pos[3] = {u->midPos.x, u->midPos.y, u->midPos.z};
				StunDeath(state, Cx(), def, u->team, pos, gs->frameNum, world);   // port 13-101
			}
			TimedUnitDestroyed(state, u->id);
		});
		SimHooks::AddUnitGiven(NAME, 0, [this](const CUnit* u, int, int) { TimedUnitGiven(state, Cx(), u->id, !u->beingBuilt, world); });
		Phases::Add(NAME, Phase::FrameStart, 0, MaskOf(EventType::UnitCreated) | MaskOf(EventType::UnitFinished), [this](const SimContext& c) {
			const TimedContext cx = Cx();
			c.events.ForEachRaised([&](const Core::SimHost::Event& e) {
				if (e.type != EventType::UnitCreated && e.type != EventType::UnitFinished) return;
				const CUnit* x = unitHandler.GetUnit(e.id);
				if (x == nullptr || x->isDead || x->unitDef == nullptr || x->unitDef->id != e.def) return;   // killed meanwhile: its destroy came first
				if (e.type == EventType::UnitCreated) TimedUnitCreated(state, cx, e.id, e.def);
				if (!x->beingBuilt) ChargeArm(state, cx, e.id, world);                       // R5: charge while idle once finished
			});
			if (Driven()) return;                                                      // the gadgets call Run
			RunDue(state, cx, c.frame, world);
			RunCrush(state, cx, c.frame, world);
			RunFootfall(state, cx, c.frame, world);
			RunTreadCrush(state, cx, c.frame, world);
			RunPulses(state, cx, c.frame, world);
			RunCharges(state, cx, c.frame, world);
		});
	}

	static TimedRulesRule* Self(lua_State* L) {
		TimedRulesRule* r = static_cast<TimedRulesRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	// Run order (docs/engine/LUA-FREE-RUN-ORDER.md): Drive() hands the passes to the gadgets' GameFrame, at layer 0 in name
	// order: Run("stun") from cmb_stun (RunDue), Run("crush") from cmb_crush, Run("charge") from cmb_charge
	static int LDrive(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r != nullptr) r->driven = true;
		return 0;
	}
	static int LRun(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr || !r->Driven()) return 0;
		const std::string pass = luaL_checkstring(L, 1);
		const TimedContext cx = r->Cx();
		if (pass == "stun") RunDue(r->state, cx, gs->frameNum, r->world);
		else if (pass == "crush") { RunCrush(r->state, cx, gs->frameNum, r->world); RunFootfall(r->state, cx, gs->frameNum, r->world); RunTreadCrush(r->state, cx, gs->frameNum, r->world); RunPulses(r->state, cx, gs->frameNum, r->world); }
		else if (pass == "charge") RunCharges(r->state, cx, gs->frameNum, r->world);
		else luaL_error(L, "Spring.KT1.TimedRules.Run: no pass %s", pass.c_str());
		return 0;
	}
	static int LChargeFire(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1), n = luaL_checkint(L, 2);
		const bool ok = ChargeFire(r->state, r->Cx(), u, n, gs->frameNum, r->world);
		lua_pushboolean(L, ok);
		return 1;
	}
	static int LChargeWind(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		ChargeWind(r->state, r->Cx(), luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkfloat(L, 3), gs->frameNum, r->world);
		return 0;
	}
	static int LChargeGrant(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1), n = luaL_checkint(L, 2);
		ChargeGrant(r->state, r->Cx(), u, n, luaL_checkfloat(L, 3), luaL_checkfloat(L, 4), gs->frameNum);   // KT1 lint: allow number-label Lua argument positions
		return 0;
	}
	static int LStunned(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushboolean(L, Stunned(r->state, luaL_checkint(L, 1)));
		return 1;
	}
	static int LSetStunEnabled(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		SetStunEnabled(r->state, luaL_checkint(L, 1), lua_toboolean(L, 2) != 0, r->world);
		return 0;
	}
	static int LHooks(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr || !lua_istable(L, 1)) return 0;
		EngineWorld& w = r->world;
		for (int* ref : {&w.energyRequest, &w.look}) {
			*ref = LUA_NOREF;
		}
		w.L = L;
		w.handle = KT1::TimedRules::LuaHandleOf(L);
		const std::pair<const char*, int*> keys[] = {{"energyRequest", &w.energyRequest}, {"look", &w.look}};
		for (const auto& [key, ref] : keys) {
			lua_getfield(L, 1, key);
			if (lua_isfunction(L, -1)) *ref = luaL_ref(L, LUA_REGISTRYINDEX);
			else lua_pop(L, 1);
		}
		return 0;
	}
	static int LStunEnd(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int32_t due = DueStep(r->state, RuleIndex(r->state, "stun"), luaL_checkint(L, 1));
		if (due == NONE) return 0;
		lua_pushnumber(L, due);
		return 1;
	}
	static int LStunLog(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_createtable(L, static_cast<int>(r->state.stunLog.size()), 0);
		int i = 0;
		for (const StunLogEntry& e : r->state.stunLog) {
			lua_createtable(L, 0, 4);   // KT1 lint: allow number-label the record's fields
			LuaPushNamedNumber(L, "frame", e.step);
			LuaPushNamedNumber(L, "unit", e.unit);
			LuaPushNamedNumber(L, "seconds", e.seconds);
			LuaPushNamedNumber(L, "weapon", e.weaponDef);
			lua_rawseti(L, -2, ++i);
		}
		return 1;
	}
	static int LCharge(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1), n = luaL_checkint(L, 2);
		const Core::DenseIndex::Slot s = r->state.units.index.SlotOf(u);
		if (s == Core::DenseIndex::NONE || n < 1 || n > MAX_UNIT_WEAPONS || !r->state.charge[s][n - 1].used) return 0;
		const ChargeSlot& c = r->state.charge[s][n - 1];
		lua_pushnumber(L, c.drawn);
		lua_pushboolean(L, c.charging);
		lua_pushboolean(L, c.started);
		lua_pushnumber(L, r->defs.charges[c.weaponDef].cost);
		return 4;   // KT1 lint: allow number-label the values pushed
	}
	static int LSetCharge(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r != nullptr) ChargeSet(r->state, r->Cx(), luaL_checkint(L, 1), luaL_checkint(L, 2), luaL_checkfloat(L, 3), r->world);
		return 0;
	}
	static int LKeepShots(lua_State* L) {
		if (TimedRulesRule* r = Self(L)) r->state.keepShots = lua_toboolean(L, 1) != 0;
		return 0;
	}
	static int LShots(lua_State* L) {
		TimedRulesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1); int i = 0;
		lua_newtable(L);
		for (const ShotLogEntry& e : r->state.shotLog) {
			if (e.unit == u) { lua_pushnumber(L, e.step); lua_rawseti(L, -2, ++i); }
		}
		return 1;
	}

	TimedRulesConfig config;
	TimedParams params;
	TimedDefs defs;
	TimedState state;
	EngineWorld world;
	bool driven = false;                       // the gadgets call Run at their places (Drive)
	int stunDefs = 0, chargeDefs = 0, crusherDefs = 0, footfallerDefs = 0, treadCrusherDefs = 0;
};

} // namespace

namespace TimedRules {
static TimedRulesRule* Running() { return static_cast<TimedRulesRule*>(Registry::Get().Find(NAME)); }
void RunChargePass() { if (TimedRulesRule* r = Running()) r->ChargePass(); }
void ChargeGranted(int32_t unit, int32_t weapon, float want, float share) { if (TimedRulesRule* r = Running()) r->Granted(unit, weapon, want, share); }
} // namespace TimedRules

KT1_REGISTER_SYSTEM(TimedRules, 4200, TimedRulesRule)

} // namespace KT1
