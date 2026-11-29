/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Damage (version 1). The combat damage rules of cmb_damage.lua and cmb_impact_patterns.lua (REQ CMB-006,
// CMB-008, CMB-022) in the engine: the UnitPreDamaged rules, the area hit of the window bombs, damage over time, the
// two-stage and incendiary patterns, and the torpedoes that split on water. death_blast stays Lua (BlastState, later).
//
// Replaces:   cmb_damage; cmb_impact_patterns (each stands down when this is on: Spring.KT1.Mode("Damage") == "on")
// Switch:     mod option kt1_damage = 0 / 1 / check; unset: the family's kt1_fam_combat
// Config:     gamedata/kt1/damage.lua (it reads the tables the gadgets read), or data/kt1/damage.json
// Hooks:      AllowChain PreDamage order 0: DamageRules, then PatternRules (the Lua layers -10 and -9); impulse factor 0.
//             SimHooks: Explosion (SplashExplosion, then PatternImpact), ProjectileCreated, ProjectileDestroyed,
//             UnitDestroyed (the unit stops blocking).
// Phase:      the gadgets' GameFrame once they call Drive(): Run("dot") from cmb_damage (-10): RunDotPulses;
//             Run("patterns") from cmb_impact_patterns (-9): RunSplits, RunPatternPulses. Undriven: all at FrameStart.
// Check:      compute only; every World write asks Check::MayWrite. Keys (docs/engine/rules/damage.md):
//               UnitPreDamaged (unit, projectile, weapon def)   AllowChain against cmb_impact_patterns' answer
//               AddDamage (unit, weapon def, n-th of the pair this step)  the amount fed to the engine
//               lastKill (unit)                                 the killing hit's amount
//               split (parent projectile)                       the children asked for
//             In check the Lua gives the damage; Spring.KT1.Damage.Within tells the rule which of its own
//             (dot, splash, stage) a hit is, and that a child spawn is the Lua's (spawn).
// Lua (synced handles only):
//   Spring.KT1.Damage.Hooks({ flightAim = fn(projectileID, unitID | nil, x, y, z), flightWeave = fn(projectileID,
//                             elmos, everyFrames) -> bool, hitEffect = fn(weaponDefID, x, y, z) })
//   Spring.KT1.Damage.Within(kind, on)                kind "dot", "splash", "stage" or "spawn"; check mode only
//   Spring.KT1.Damage.LastKill(unitID)                -> amount, before, max | nothing
//   Spring.KT1.Damage.Splits()                        -> torpedoes that split
//   Spring.KT1.Damage.Drive()                         the passes run from Run, at the gadgets' places (on and check)
//   Spring.KT1.Damage.Run(pass)                       "dot" or "patterns": that pass for this step
// Determinism: the Core's lists in schedule or id order; unit queries in the engine's quad-field order, as the Lua's.
// Doc:        game-build docs/engine/rules/damage.md

#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/GameHelper.h"
#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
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
#include "Game/KT1/Rules/Damage/DamageWorld.h"

namespace KT1 {
namespace {

using namespace Core::Damage;
using Core::SimHost::Phase;

using namespace DamageWorldImpl;

class DamageRule : public Rule {
public:
	// the last three: on by default (yes, the flip: proven 2026-11-28), honours the check-mode contract (yes), sees intel's fakes (no)
	DamageRule() : Rule({NAME, 1, true, "cmb_damage; cmb_impact_patterns", true, true, false}) {}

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
	}

	void Start() override {
		check = SwitchMode() == Mode::Check;
		world.check = check;
		world.truceUntil = TruceSeconds() * static_cast<float>(GAME_SPEED);
		params = MakeParams(config, GAME_SPEED);
		BuildDefs();
		state.Init(MAX_UNITS);
		Register();
		LOG("[KT1] %s: %d weapon defs with rules, %d split, %d splash; mode=%s", NAME, ruled, splitDefs, splashDefs,
		    ModeName(SwitchMode()));
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Hooks", LHooks);
		LuaPushRawNamedCFunc(L, "Within", LWithin);
		LuaPushRawNamedCFunc(L, "LastKill", LLastKill);
		LuaPushRawNamedCFunc(L, "Splits", LSplits);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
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
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		defs.units.assign(uds.size(), UnitRules{});
		if (!defs.units.empty()) defs.units[0].damageable = false;                     // no def: as damageable[nil] (C-DMG-2)
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			UnitRules& u = defs.units[id];
			const std::string* dmg = Param(ud.customParams, "cmb_damageable");
			const std::string* code = Param(ud.customParams, "eco_code");
			u.damageable = dmg == nullptr || *dmg != "0";
			u.profiled = code != nullptr;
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
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) { world.ClearBlocking(u->id); });
		Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext& c) {
			if (driven) return;                                                        // the gadgets call Run
			Pass("dot", c.frame);
			Pass("patterns", c.frame);
		});
	}

	// a pass of the step, at the Lua's place (cmb_damage -10: dot; cmb_impact_patterns -9: patterns); false: no such pass
	bool Pass(const std::string& pass, int32_t frame) {
		if (pass == "dot") { RunDotPulses(state, defs, frame, world); return true; }
		if (pass == "patterns") {
			RunSplits(state, defs, params, frame, world);
			RunPatternPulses(state, defs, frame, world);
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
		if (h.L == L) h.Clear();                                                      // the same state: free its refs
		else h = LuaHooks{};                                                          // a reloaded state: the old one is gone
		h.L = L;
		const std::pair<const char*, int*> keys[] = {{"flightAim", &h.flightAim}, {"flightWeave", &h.flightWeave}, {"hitEffect", &h.hitEffect}, {"dotTick", &h.dotTick}};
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

	DamageConfig config;
	DamageParams params;
	DamageDefs defs;
	DamageState state;
	EngineWorld world;
	bool check = false;
	bool driven = false;                       // the gadgets call Run at their places (Drive)
	bool spawning = false;
	int ruled = 0, splitDefs = 0, splashDefs = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Damage, 4150, DamageRule)   // 4100 is FxEvents (S30)

} // namespace KT1
