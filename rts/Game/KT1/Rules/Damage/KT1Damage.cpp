/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Damage (version 1). The combat damage rules of cmb_damage.lua and cmb_impact_patterns.lua (REQ CMB-006,
// CMB-008, CMB-022) in the engine: the UnitPreDamaged rules, the area hit of the window bombs, damage over time, the
// two-stage and incendiary patterns, the torpedoes that split on water, and the death blasts and falls of death_blast.lua
// (REQ SPC-014, CMB-008 R5 and R7, MOV-014; Core/Damage/BlastState, step S21b).
//
// Replaces:   cmb_damage; cmb_impact_patterns; death_blast (each stands down when this is on: Spring.KT1.Mode("Damage") == "on";
//             death_blast keeps a bridge: GG.SpcExp, GG.RemoveWithoutBlast and the hooks below)
// Switch:     mod option kt1_damage = 0 / 1; unset: the family's kt1_fam_combat
// Config:     gamedata/kt1/damage.lua (it reads the tables the gadgets read), or data/kt1/damage.json
// Hooks:      AllowChain PreDamage order 0: DamageRules, then PatternRules (the Lua layers -10 and -9); impulse factor 0.
//             SimHooks: Explosion (SplashExplosion, then PatternImpact, then ClusterImpact, 07-061), ProjectileCreated, ProjectileDestroyed,
//             UnitDestroyed (the unit stops blocking; its death blast), UnitDamaged (the fall of an aircraft at its killing hit).
// Phase:      the gadgets' GameFrame once they call Drive(): Run("dot") from cmb_damage (-10): RunDotPulses;
//             Run("patterns") from cmb_impact_patterns (-9): RunSplits, RunPatternPulses; Run("blasts") from death_blast
//             (0): RunBlasts. Undriven: all at FrameStart. FrameStart always takes the UnitCreated events (death_blast's).
// Lua (synced handles only):
//   Spring.KT1.Damage.Hooks({ flightAim = fn(projectileID, unitID | nil, x, y, z), flightWeave = fn(projectileID,
//                             elmos, everyFrames) -> bool, hitEffect = fn(weaponDefID, x, y, z), dotTick = fn(unit, x, y, z,
//                             radius), and the death blast's: noBlast = fn(unitID, clear) -> bool (GG.RemoveWithoutBlast),
//                             cargoNoBlast = fn(unitID, weaponDefID) -> bool, cargoFall = fn(unitID, team, attacker,
//                             attackerTeam), shieldBlast = fn(x, y, z, radius, damage, type, unitID) -> handle | nil,
//                             shelter = fn(handle, unitID, amount) -> amount, crashTrail = fn(unitID), crashBurst = fn(x, y, z), scorch = fn(x, y, z),
//                             blastLog = fn(entry) })     a later call replaces only the keys it gives
//   Spring.KT1.Damage.LastKill(unitID)                -> amount, before, max | nothing
//   Spring.KT1.Damage.Splits()                        -> torpedoes that split
//   Spring.KT1.Damage.Drive()                         the passes run from Run, at the gadgets' places 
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
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/PassDoors.h"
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
#include "Sim/Units/UnitDefHandler.h"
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
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Damage/DamageWorld.h"
#include "Game/KT1/Rules/Damage/DamageBlastDefs.h"
#include "Game/KT1/Rules/Damage/DamageSaveAdapter.h"

namespace KT1 {
namespace {

using namespace Core::Damage;
using Core::SimHost::EventType;
using Core::SimHost::Phase;

using namespace DamageWorldImpl;

constexpr const char* DOT = "Combat damage";
constexpr const char* PATTERNS = "Combat impact patterns";
constexpr const char* BLASTS = "Death blasts";

class DamageRule : public Rule, public Damage::Detail::Answers {
public:
	// the last four: on by default (yes, the flip: proven 2026-11-28), check-mode contract (no), intel's fakes (no), saved (H06)
	DamageRule() : Rule({NAME, 1, true, "cmb_damage; cmb_impact_patterns; death_blast", true, false, false, Core::Registry::Persist::Saved}) {}
	bool Live() const override { return Enabled(); }   // DamageApi.h (S22-pre), given in Start
	bool CrashKillAt(int32_t unit, Core::Damage::CrashKill& out) const override {
		if (!blast.marked.InRange(unit)) return false;
		const Core::DenseIndex::Slot s = blast.marked.SlotOf(unit);
		if (s == Core::DenseIndex::NONE || !blast.crashKill[s].set) return false;
		out = blast.crashKill[s];
		return true;
	}
	int32_t CrashingSinceOf(int32_t unit) const override {
		const Core::DenseIndex::Slot s = blast.marked.InRange(unit) ? blast.marked.SlotOf(unit) : Core::DenseIndex::NONE;
		return s != Core::DenseIndex::NONE ? blast.crashingSince[s] : NONE;
	}
	bool CrashContactAt(int32_t unit, Core::Damage::CrashContact& out) const override {
		const Core::DenseIndex::Slot s = blast.marked.InRange(unit) ? blast.marked.SlotOf(unit) : Core::DenseIndex::NONE;
		if (s == Core::DenseIndex::NONE || !blast.crashContact[s].set) return false;
		out = blast.crashContact[s];
		return true;
	}
	const Core::Damage::BlastDef* BlastDefOf(int32_t unitDef) const override {
		const Core::Damage::BlastDef* e = blastDefs.Unit(unitDef);
		return (e != nullptr && e->present) ? e : nullptr;
	}
	float ArmourMultOf(int32_t def, const char* type) const override { return UnitDefArmourMult(armour, defs, def, type); }

	float DeathDelay() const override { return config.death_delay_s; }
	float LandDeathToWreck() const override { return config.land_death_to_wreck_s; }
	float ShipDeathToWreck() const override { return config.ship_death_to_wreck_s; }
	float FirstHitAmountOf(int32_t wd, float d) const override { return FirstHitAmount(defs, params, wd, d); }
	bool SplitShotDown(int32_t projectile, const float (&pos)[3]) override { return ClusterKilled(state, defs, projectile, pos, gs->frameNum, world); }
	// the hit's way without a hit (DamageApi.h KillInAir); the fall leaves it at no health, as a killing hit does
	bool FallKilled(int32_t unit) override {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->isDead || u->unitDef == nullptr) return false;
		if (u->IsCrashing()) return true;                                              // dead already: Unit::Kill does nothing twice
		UnitDamage d;
		d.unit = u->id; d.unitDef = u->unitDef->id; d.team = u->team; d.killed = true;
		Damaged(d);
		if (!u->IsCrashing()) return false;
		u->health = std::min(u->health, 0.0f);   // KT1 lint: allow direct-write the callers write (Doors::KillAsHit)
		return true;
	}
	void SplitShotStopped(int32_t projectile, const float (&pos)[3]) override { FragmentImpact(state, defs, params, projectile, pos, world); }
	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	// gamedata/kt1/damage.lua: the values the gadgets read (cmb_values.lua, eco_values.lua V.pattern)
	void LoadConfig(const LuaTable& t) override {
		DamageConfig& c = config;
		c.elmos_per_mu = t.GetFloat("elmos_per_mu", c.elmos_per_mu);
		c.death_threshold = t.GetFloat("death_threshold", c.death_threshold);
		c.wall_spill_fraction = t.GetFloat("wall_spill_fraction", c.wall_spill_fraction);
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
		LoadBlastConfig(t, c);                                                         // the death blast (DamageBlastDefs.h)
	}

	void Start() override {
		world.truceUntil = TruceSeconds() * static_cast<float>(GAME_SPEED);
		params = MakeParams(config, GAME_SPEED);
		BuildDefs();
		const WeaponDef* blastWd = weaponDefHandler->GetWeaponDef(config.blast_weapon);
		blastParams = MakeBlastParams(config, GAME_SPEED, blastWd != nullptr ? blastWd->id : NONE);
		const WeaponDef* scorch = weaponDefHandler->GetWeaponDef("sp_death_unit");
		world.scorchWeapon = scorch != nullptr ? scorch->id : NONE;
		world.burstLift = config.crash_burst_lift;
		driven = true;                                                                 // the passes
		state.Init(MAX_UNITS);
		blast.Init(MAX_UNITS);
		world.falling = &blast.falling;
		Register();
		Damage::Detail::Provide(this);
		LOG("[KT1] %s: %d weapon defs with rules, %d split, %d splash, %d unit defs with a death blast; mode=%s", NAME, ruled,
		    splitDefs, splashDefs, blastDefsCount, ModeName(SwitchMode()));
	}

	// the Lua gadgets' places (game-build docs/engine/LUA-FREE-RUN-ORDER.md)
	void LuaPasses(std::vector<LuaPass>& out) const override {
		out.push_back({DOT, -10, {"GameFrame"}, {}, {}});       // DESIGN: the gadget layers
		out.push_back({PATTERNS, -9, {"GameFrame"}, {}, {}});   // DESIGN: the gadget layers
		out.push_back({BLASTS, 0, {"GameFrame", "UnitCreated", "UnitDamaged", "UnitDestroyed"}, {}, {}});
	}
	void RunPass(const std::string& name, int frame) override { Pass(name == DOT ? "dot" : name == PATTERNS ? "patterns" : "blasts", frame); }
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		if (callin == "UnitCreated") EcoFrameApi::NoBlast(luaL_checkint(L, first), false);   // an earlier unit's mark
		return PassDoors::Answer(L, first, callin, {{"UnitCreated", LBlastCreated, {0}}, {"UnitDamaged", LBlastDamaged, {0, 7, 9, 4}},   // DESIGN: the call-ins' arguments
			{"UnitDestroyed", LBlastDied, {0, 6}}});   // DESIGN: the call-in's arguments
	}

	bool PassHit(const std::string&, const Blow& hit) override {
		const CUnit* u = driven ? unitHandler.GetUnit(hit.unit) : nullptr;   // as CallInUnit
		if (u != nullptr) Damaged(HitOn(*u, hit.attacker != NONE_THERE ? hit.attacker : NONE, hit.attacker != NONE_THERE ? hit.attackerTeam : NONE, hit.paralyzer));
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Hooks", LHooks);
		LuaPushRawNamedCFunc(L, "LastKill", LLastKill);
		LuaPushRawNamedCFunc(L, "Splits", LSplits);
		LuaPushRawNamedCFunc(L, "SetValues", LSetValues);
		LuaPushRawNamedCFunc(L, "Values", LValues);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "BlastRecord", LBlastRecord);
		LuaPushRawNamedCFunc(L, "BlastWork", LBlastWork);
		LuaPushRawNamedCFunc(L, "BlastLog", LBlastLog);
		LuaPushRawNamedCFunc(L, "BlastCreated", LBlastCreated);
		LuaPushRawNamedCFunc(L, "BlastDamaged", LBlastDamaged);
		LuaPushRawNamedCFunc(L, "BlastDied", LBlastDied);
	}

	// LUA-FREE H06 part 2: what is kept and why, DamageSaveAdapter.h and Core/Damage/DamageSave.h
	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { SaveAll(state, blast, AdapterOf(driven, world), out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		AdapterSave a;
		if (version != SAVE_VERSION || !LoadRule(in, defs, state, blast, a, world)) return false;
		driven = true;
		return true;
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
			w.radius = aoe;   // damageAreaOfEffect is already the radius (WeaponDef.cpp halves areaOfEffect, weapon_def.lua's diameter);
			                  // cmb_damage's / 2 halved it again: pulses must repeat in the first hit's radius (CMB-006 R6, CMB-022 R3, R4)
			w.dotTime = Number(cp, "dot_time", 0);
			w.dotPulses = Number(cp, "dot_pulses", 0);
			if (Param(cp, "scan_interval") != nullptr) {                                 // cmb_damage's WD
				w.rules = true;
				ruled += 1;
				const std::string* ff = Param(cp, "friendly_fire");
				const std::string* self = Param(cp, "self_damage");
				w.friendlyFire = ff == nullptr || *ff != "0";             // PARITY:D20 DamageFriendly unset = true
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
				if (*pattern == "burst_fragments") {
					w.pattern = Pattern::Fragment;
					w.fragCount = static_cast<int32_t>(std::floor(Number(cp, "frag_count", 0)));
					w.fragHeightMu = Number(cp, "frag_height_mu", 0);
					w.fragRadiusMu = Number(cp, "frag_radius_mu", 0);
					w.fragChildSpeed = Number(cp, "frag_child_speed", 0);
					w.frag2Count = static_cast<int32_t>(std::floor(Number(cp, "frag2_count", 0)));
					w.frag2HeightMu = Number(cp, "frag2_height_mu", 0);
					w.frag2RadiusMu = Number(cp, "frag2_radius_mu", 0);
					w.frag2ChildSpeed = Number(cp, "frag2_child_speed", 0);
					w.fragSpeedRangeMu = Number(cp, "frag_speed_range", w.fragSpeedRangeMu);
					w.fragSideMu = Number(cp, "frag_side_speed", 0);
					w.fragCentre = Number(cp, "frag_centre", 1) != 0;
					w.fragAngleStep = Number(cp, "frag_angle_step", 0);
					w.fragAngleVary = Number(cp, "frag_angle_vary", 0);
					w.fragSightMu = Number(cp, "frag_sight_r", 0);
					w.fragSightS = Number(cp, "frag_sight_s", 0);
					splitDefs += 1;
				}
				if (*pattern == "cluster_visual") {
					w.pattern = Pattern::ClusterVisual;
					w.clusterCount = static_cast<int32_t>(std::floor(Number(cp, "cluster_count", 0)));
					const std::string* child = Param(cp, "cluster_child_weapon");
					const WeaponDef* childWd = child != nullptr ? weaponDefHandler->GetWeaponDef(*child) : nullptr;
					w.clusterChildWeapon = childWd != nullptr ? childWd->id : NONE;
					splitDefs += 1;
				}
			}
			const std::string* weave = Param(cp, "split_weave");   // DS-000222: on a cluster's child def too
			w.splitDecaying = weave != nullptr && *weave == "decaying";
			if (const std::string* childName = Param(cp, "cluster_child_weapon")) {   // 07-061: cluster munitions
				const WeaponDef* childWd = weaponDefHandler->GetWeaponDef(*childName);
				if (childWd != nullptr) {   // an unresolved name disables the cluster
					w.clusterChildWeapon = childWd->id;
					w.clusterCount = static_cast<int32_t>(std::floor(Number(cp, "cluster_count", 0)));
					const std::string* trigger = Param(cp, "cluster_trigger");
					w.clusterTrigger = trigger != nullptr && *trigger == "impact" ? ClusterTrigger::Impact
						: trigger != nullptr && *trigger == "water" ? ClusterTrigger::Water
						: trigger != nullptr && *trigger == "time" ? ClusterTrigger::Time
						: trigger != nullptr && *trigger == "killed" ? ClusterTrigger::Killed : ClusterTrigger::None;
					w.clusterTimeS = Number(cp, "cluster_time_s", -1);   // 07-019: the Time trigger
					w.clusterDamageShare = Number(cp, "cluster_damage_share", -1);
					const std::string* mode = Param(cp, "cluster_vel_mode");
					w.clusterVelMode = mode != nullptr && *mode == "scatter" ? ClusterVelMode::Scatter
						: mode != nullptr && *mode == "rows" ? ClusterVelMode::Rows : ClusterVelMode::Inherit;
					w.clusterVelScale = Number(cp, "cluster_vel_scale", 1);
					if (const std::string* rows = Param(cp, "cluster_vel_rows")) {   // 07-019: "a,b,c,d,e,f;..." per child
						std::string cell;
						for (const char ch : *rows + ";") {
							if (ch == ',' || ch == ';') {
								if (!cell.empty()) w.clusterVelRows.push_back(std::strtof(cell.c_str(), nullptr));
								cell.clear();
							} else if (ch != ' ') {
								cell += ch;
							}
						}
						if (w.clusterVelRows.size() % 6 != 0) w.clusterVelRows.clear();   // malformed: Rows falls back to Scatter
					}
					w.clusterVyMin = Number(cp, "cluster_vy_min", w.clusterVyMin);
					w.clusterVyMax = Number(cp, "cluster_vy_max", w.clusterVyMax);
					w.clusterVhMin = Number(cp, "cluster_vh_min", w.clusterVhMin);
					w.clusterVhMax = Number(cp, "cluster_vh_max", w.clusterVhMax);
				}
			}
		}
		armour.Build(config);
		const auto& uds = unitDefHandler->GetUnitDefsVec();
		defs.units.assign(uds.size(), UnitRules{});
		blastDefs.units.assign(uds.size(), BlastDef{});
		world.blastType.assign(uds.size(), std::string());   // with blastDefsCount, filled below
		blastDefsCount = 0;
		if (!defs.units.empty()) defs.units[0].damageable = false;                     // no def: as damageable[nil] (C-DMG-2)
		for (size_t id = 1; id < uds.size(); ++id) {
			const UnitDef& ud = uds[id];
			UnitRules& u = defs.units[id];
			const std::string* dmg = Param(ud.customParams, "cmb_damageable");
			const std::string* code = Param(ud.customParams, "eco_code");
			u.damageable = dmg == nullptr || *dmg != "0";
			u.profiled = code != nullptr;
			if (code != nullptr && code->find("-WALL-") != std::string::npos) u.kind |= KIND_WALL;
			if (code != nullptr && code->find("-HBOMB-") != std::string::npos) u.kind |= KIND_STRATEGIC_BOMBER;
			// REQ CMB-007 R1 (death_blast armourOf): cmb_armour_class, else armour_profile, else the default class
			const std::string* cls = Param(ud.customParams, "cmb_armour_class") ? Param(ud.customParams, "cmb_armour_class") : Param(ud.customParams, "armour_profile");
			u.armourClass = armour.ClassIndex(cls != nullptr ? *cls : config.default_armour_class);
			const BlastDefSource src = BlastSource(ud, code);   // DamageBlastDefs.h
			blastDefs.units[id] = MakeBlastDef(src, config, armour);   // spc_death ForDef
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

	BlastContext Bx() const { return BlastContext{defs, blastDefs, armour, blastParams}; }

	// REQ SPC-014, CMB-008 R5: a unit's death, as death_blast's UnitDestroyed
	void Died(const CUnit* u, int weaponDefID) {
		const int32_t def = u->unitDef != nullptr ? u->unitDef->id : NONE;
		world.deadDef[u->id] = def;
		const BlastDef* e = blastDefs.Unit(def);
		// GG.RemoveWithoutBlast: read where the Lua reads it (a death blast, not falling), cleared by the bridge in on mode
		if (e != nullptr && e->present && !blast.falling.Contains(u->id) && world.NoBlastMark(u->id, true))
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

	static UnitDamage HitOn(const CUnit& u, int32_t attacker, int32_t attackerTeam, bool paralyzer) {
		UnitDamage d;
		d.unit = u.id;
		d.unitDef = u.unitDef != nullptr ? u.unitDef->id : NONE;
		d.team = u.team;
		d.attacker = attacker;
		d.attackerTeam = attackerTeam;
		d.paralyzer = paralyzer;
		return d;
	}
	// REQ MOV-014 R1, SPC-014 R3: a hit, as death_blast's UnitDamaged
	void Damaged(const UnitDamage& d) {
		BlastUnitDamaged(blast, Bx(), d, gs->frameNum, world);
		Drain();
	}

	// the blasts that went off since the last call: to the blastLog hook when asked
	void Drain() {
		if (blast.log.empty()) return;
		std::vector<BlastRecord> done;
		done.swap(blast.log);
		for (const BlastRecord& b : done) {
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
			float burst[3] = {pos[0], pos[1], pos[2]};
			ShieldsApi::BurstAt(static_cast<int32_t>(p.projectileID), burst);           // stopped by a bubble in this step: its pulses go off there
			ExplosionAt(state, defs, wdID, static_cast<int32_t>(p.projectileID), burst);   // before its damage: the pulses' centre
			SplashExplosion(state, defs, params, wdID, pos, attacker, world);          // cmb_damage (-10)
			PatternImpact(state, defs, params, wdID, burst, attacker, gs->frameNum,      // cmb_impact_patterns (-9)
				{p.hitObject.GetStruck(), p.hitObject.GetCause()});
			ClusterExplosion(state, defs, params, wdID, pos, attacker, static_cast<int32_t>(p.projectileID), world,   // takes a cluster_visual parent first
				{p.hitObject.GetStruck(), p.hitObject.GetCause()});
			FragmentImpact(state, defs, params, static_cast<int32_t>(p.projectileID), burst, world);
			const CUnit* hitUnit = p.hitObject.GetTyped<CUnit>();
			const bool airHit = hitUnit != nullptr && hitUnit->IsInAir();   // 07-061: an air hit spawns no cluster (latch taken)
			ClusterImpact(state, defs, static_cast<int32_t>(p.projectileID), pos, airHit, gs->frameNum, world);
			return false;
		});
		SimHooks::AddProjectileCreated(NAME, 0, [this](const CProjectile* p) {
			if (!p->weapon) return;
			const CWeaponProjectile* w = static_cast<const CWeaponProjectile*>(p);
			if (w->GetWeaponDef() == nullptr) return;
			ProjectileCreated(state, defs, p->id, static_cast<int32_t>(p->GetOwnerID()), w->GetWeaponDef()->id);
		});
		SimHooks::AddProjectileDestroyed(NAME, 0, [this](const CProjectile* p) { ProjectileDestroyed(state, p->id); });
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int weaponDefID) {
			world.ClearBlocking(u->id);                                                // cmb_damage (-10)
			if (!driven) Died(u, weaponDefID);                                         // driven: death_blast calls BlastDied (0)
		});
		// order 1: after Veterancy (0) has recorded the lethal hit's share, which AirFall then pays (DS-000021)
		SimHooks::AddUnitDamaged(NAME, 1, [this](const CUnit* u, const CUnit* a, float, int, int, bool paralyzer) {
			if (driven) return;                                                        // death_blast calls BlastDamaged
			Damaged(HitOn(*u, a != nullptr ? a->id : NONE, a != nullptr ? a->team : NONE, paralyzer));
		});
		Phases::Add(NAME, Phase::FrameStart, 0, MaskOf(EventType::UnitCreated), [this](const SimContext& c) {
			c.events.ForEachRaised([&](const Core::SimHost::Event& e) {               // death_blast UnitCreated: an earlier unit's marks
				if (e.type != EventType::UnitCreated) return;
				const CUnit* x = unitHandler.GetUnit(e.id);
				if (driven) return;                                                    // death_blast calls BlastCreated at the call-in
				if (x != nullptr && !x->isDead && x->unitDef != nullptr && x->unitDef->id == e.def) {
					state.UnitCreated(e.id);
					BlastUnitCreated(blast, e.id);
				}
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
		// PARITY: faf-re ferry beacon, its OnDamage is empty: a ferry route's marker takes no damage or push
		if (markerDef < 0) {
			const UnitDef* m = unitDefHandler != nullptr ? unitDefHandler->GetUnitDefByName("ord_ferry_marker") : nullptr;
			markerDef = m != nullptr ? m->id : 0;
		}
		if (markerDef > 0 && d.unit->unitDef != nullptr && d.unit->unitDef->id == markerDef) {
			damage = 0.0f;
			impulseMult = 0.0f;
			return;
		}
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
		const HitResult r = PatternRules(state, defs, params, hit, first, world);
		damage = r.damage;
		impulseMult *= r.impulse;
	}

	int markerDef = -1;   // ord_ferry_marker's def id; -1 not looked up, 0 none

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
		lua_getfield(L, 1, "blastLog");
		if (lua_isfunction(L, -1)) h.blastLog = luaL_ref(L, LUA_REGISTRYINDEX);
		else lua_pop(L, 1);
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

	// Debug.SetValues({ death_threshold, death_delay_s, two_stage_first_fraction, two_stage_second_fraction, two_stage_second_delay_s } | nil):
	// a test fixture's overlay on the loaded values (GG.Cmb.UseFixture, GG.CmbPatterns.UseValues); nil: the loaded values again
	static int LSetValues(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		if (!r->haveBase) { r->base = r->config; r->haveBase = true; }
		r->config = r->base;
		if (lua_istable(L, 1)) {
			DamageConfig& c = r->config;
			const auto Get = [L](const char* key, float& v) {
				lua_getfield(L, 1, key);
				if (lua_isnumber(L, -1)) v = lua_tofloat(L, -1);
				lua_pop(L, 1);
			};
			Get("death_threshold", c.death_threshold);
			Get("death_delay_s", c.death_delay_s);
			Get("two_stage_first_fraction", c.two_stage_first_fraction);
			Get("two_stage_second_fraction", c.two_stage_second_fraction);
			Get("two_stage_second_delay_s", c.two_stage_second_delay_s);
		}
		r->params = MakeParams(r->config, GAME_SPEED);
		return 0;
	}

	// Values() -> { death_threshold, death_delay_s (nil: unset), land_death_to_wreck_s, two_stage_first_fraction, two_stage_second_fraction,
	// two_stage_second_delay_s }: what the rule runs on now (the overlay of SetValues included)
	static int LValues(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		const DamageConfig& c = r->config;
		lua_newtable(L);
		const auto Put = [L](const char* key, float v) { lua_pushnumber(L, v); lua_setfield(L, -2, key); };
		Put("death_threshold", c.death_threshold);
		if (c.death_delay_s >= 0) Put("death_delay_s", c.death_delay_s);
		Put("land_death_to_wreck_s", c.land_death_to_wreck_s);
		Put("ship_death_to_wreck_s", c.ship_death_to_wreck_s);
		Put("two_stage_first_fraction", c.two_stage_first_fraction);
		Put("two_stage_second_fraction", c.two_stage_second_fraction);
		Put("two_stage_second_delay_s", c.two_stage_second_delay_s);
		return 1;
	}

	static int LDrive(lua_State* L) {
		DamageRule* r = Self(L);
		if (r != nullptr) r->driven = true;
		return 0;
	}

	static int LRun(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr || !r->driven) return 0;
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
		r->state.UnitCreated(u->id);
		BlastUnitCreated(r->blast, u->id);
		return 0;
	}
	static int LBlastDamaged(lua_State* L) {
		DamageRule* r = nullptr;
		const CUnit* u = CallInUnit(L, r);
		if (u == nullptr) return 0;
		r->Damaged(HitOn(*u, lua_isnumber(L, 2) ? lua_toint(L, 2) : NONE, lua_isnumber(L, 3) ? lua_toint(L, 3) : NONE, lua_toboolean(L, 4) != 0));   // KT1 lint: allow number-label the Lua arguments
		return 0;
	}
	static int LBlastDied(lua_State* L) {
		DamageRule* r = nullptr;
		const CUnit* u = CallInUnit(L, r);
		if (u == nullptr) return 0;
		r->Died(u, lua_isnumber(L, 2) ? lua_toint(L, 2) : NONE);
		return 0;
	}

	static int LBlastWork(lua_State* L) {
		if (DamageRule* r = Self(L)) { lua_pushnumber(L, r->blast.work); return 1; } return 0;
	}
	static int LBlastLog(lua_State* L) {
		DamageRule* r = Self(L);
		if (r == nullptr) return 0;
		r->world.luaLog = lua_toboolean(L, 1) != 0;
		r->blast.keepLog = r->world.luaLog;
		return 0;
	}

	DamageConfig config;
	DamageParams params;
	DamageConfig base;           // the loaded values, kept for SetValues(nil)
	bool haveBase = false;
	DamageDefs defs;
	DamageState state;
	ArmourTable armour;
	BlastDefs blastDefs;
	BlastParams blastParams;
	BlastState blast;
	EngineWorld world;
	bool driven = false;                       // the gadgets call Run at their places (Drive)
	int ruled = 0, splitDefs = 0, splashDefs = 0, blastDefsCount = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Damage, 4150, DamageRule)   // 4100 is FxEvents (S30)

} // namespace KT1
