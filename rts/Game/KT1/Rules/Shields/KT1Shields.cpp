/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Shields (version 1). Bubble, personal, personal-bubble, transport and anti-artillery shields: absorbing,
// spill, collapse, recharge, regeneration, upkeep and decay, area hits under bubbles (LUA-FREE S22, COMBAT §10).
//
// Replaces:   the rules of LuaRules/Gadgets/cmb_shields.lua, which hands its call-ins over (same call-in, same layer -5) and
//             keeps GG.Shields as a bridge
// Switch:     mod option kt1_shields = 0 / 1; on by the archive marker; family combat. No check mode: it feeds back into what it reads
// Config:     gamedata/kt1/shields.lua
// Needs:      Economy on (the upkeep is a share consumer, ECO-003 v6)
// Unit data:  customParams shd_kind, shd_max_health, shd_radius (map units), shd_center_height, shd_patch_life, shd_decay_time,
//             shd_hull (elmos "hx hy hz mx my mz": the dome round the hull, drawn and hit; game-build tools/fx/fit_shield_hull.py),
//             shd_regen_rate, shd_regen_delay, shd_recharge_time, shd_drain_recharge_time, shd_upkeep_energy, shd_absorb, shd_tier_* (a second tier an installed upgrade switches to; shd_tier_kind, shd_tier_center_height)
//             ("type:mult,..."), shd_spill, cmb_armour_class / armour_profile; per weapon damages[0], damage_type, the area
//             of effect, customParams artillery, BeamLaser
// Phases:     none: the gadget's call-ins drive it
// State:      Core/Shields: each shield; flights, blasts and the blasts by shooter (ShieldBook)
// Saved game: Persist::Saved, Core/Shields/ShieldSave.h
// Writes:     the deletion of a stopped shot, unit rules params shield_health, shield_up, shield_flicker (in LOS), the
//             upkeep request
// Lua (synced handles only), called by cmb_shields.lua:
//   UnitCreated(u, def), Adopt(u, def) (a unit made before the gadget; one it has is left alone), ProjectileCreated(pro, owner, wd);
//   UnitDestroyed(u), ProjectileDestroyed(pro), Explosion(wd, x, y, z, owner, pro), GameFrame(f) -> whether notes wait
//   PreDamaged(u, damage, wd, pro, attacker) -> damage, whether the shot is stopped (impulse 0), whether notes wait
//   Take() -> the notes since: look-only messages ({ msg = true, name, ... }) and GG.Shields.log entries
//   Hit, Blast (-> a handle), Shelter, Room, TopUp, Inside, Overlap, Centre, SetDecayTime: as GG.Shields'
//   All() -> the shield units, ascending; Get(u) -> health, up, regenAt, reason; Def(unitDef) -> kind, max, radius, height;
//   Set(u, "health" | "up" | "regenAt", value)
//   SetRules(spill, recharge, returnRatio, returnLargeStore | nil, returnAmount | nil): a dev fixture's values
// Determinism: flights ascending projectile id; shields ascending unit id; units in a sphere in the engine's quad order.
// Doc:        game-build docs/engine/rules/shields.md

#include "Game/KT1/Data/Check.h"
#include "ShieldsWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Economy/EnergyReturn.h"
#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Core/Shields/ShieldSave.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"
#include "System/TimeProfiler.h"
#include "System/float3.h"

namespace KT1 {
namespace {

namespace SH = Core::Shields;
constexpr int CMD_DISCHARGE = 39560;   // DESIGN (2026-12-11): the custom order that discharges a shield
using Core::SimHost::Phase;
using Data::Param;
using Data::ParamNumber;

constexpr const char* NAME = "Shields";
constexpr int32_t NONE = SH::NONE;
constexpr int32_t GONE_SENT = -1;   // DESIGN: the gadget's shield_state value for a unit that is gone

const char* KindName(SH::Kind k) {
	switch (k) {
		case SH::Kind::Bubble: return "bubble";
		case SH::Kind::Personal: return "personal";
		case SH::Kind::PersonalBubble: return "personal_bubble";
		case SH::Kind::Transport: return "transport";
		case SH::Kind::AntiArtillery: return "anti_artillery";
		case SH::Kind::Czar: return "air_hull";
		case SH::Kind::Other: break;
	}
	return "other";
}
const char* ReasonName(SH::Reason r) {
	switch (r) {
		case SH::Reason::Collapsed: return "collapsed";
		case SH::Reason::Carried: return "carried";
		case SH::Reason::Drained: return "drained";
		case SH::Reason::None: case SH::Reason::Off: case SH::Reason::Building: break;
	}
	return "off";
}

class ShieldsRule : public Rule {
public:
	ShieldsRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_shields.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void LoadConfig(const LuaTable& cfg) override {
		elmosPerMu = cfg.GetFloat("elmos_per_mu", 0);
		state.values.spillDefault = cfg.GetFloat("spill_fraction_default", 0);
		state.values.rechargeDefault = cfg.GetFloat("recharge_time_default", 0);
		state.values.decayDefault = cfg.GetFloat("decay_time", 0);
		returnRatio = cfg.GetFloat("energy_return_ratio", 0);
		returnLargeStore = cfg.GetFloat("energy_return_large_store", NONE);
		returnAmount = cfg.GetFloat("energy_return_amount", NONE);
		const LuaTable classes = cfg.SubTable("armour");
		for (int i = 1; i <= classes.GetLength(); ++i) {
			const LuaTable c = classes.SubTable(i);
			auto& mults = world.armour[c.GetString("name", "")];
			const LuaTable list = c.SubTable("mults");
			for (int k = 1; k <= list.GetLength(); ++k) {
				const LuaTable m = list.SubTable(k);
				mults[m.GetString("type", "")] = m.GetFloat("mult", 1);
			}
		}
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("spill_fraction_default", state.values.spillDefault);
		v.Add("recharge_time_default", state.values.rechargeDefault);
		v.Add("decay_time", state.values.decayDefault);
		v.Add("energy_return_ratio", returnRatio);
	}

	void Start() override {
		const Rule* eco = Registry::Get().Find("Economy");
		if (eco == nullptr || eco->SwitchMode() != Mode::On) {
			LOG_L(L_FATAL, "[KT1] kt1_shields needs kt1_economy on (the upkeep is one of its requests)");
			std::abort();
		}
		state.stepsPerSecond = Core::Rate::StepsPerSecond();
		ReadDefs();
		consumer = Economy::AddConsumer(NAME, this, [](void*, const SimContext&, int, uint32_t, float) {});
	}

	void LuaPasses(std::vector<LuaPass>& out) const override {
		LuaPass p{"Shields", -5, {"GameFrame", "UnitCreated", "UnitDestroyed", "ProjectileCreated", "ProjectileDestroyed", "Explosion", "UnitPreDamaged", "AllowCommand"}, {}, {}};   // DESIGN: the gadget layer
		for (int id = 0; id < static_cast<int>(weaponDefHandler->NumWeaponDefs()); ++id) {
			p.shots.push_back(id);
			if (weaponDefHandler->GetWeaponDefByID(id)->damages.damageAreaOfEffect > 1) p.blasts.push_back(id);
		}
		out.push_back(std::move(p));
	}
	void RunPass(const std::string&, int frame) override {
		Step(frame);
		Flush();
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		if (callin == "AllowCommand") {
			const bool ours = lua_toint(L, first + 3) == CMD_DISCHARGE;   // DESIGN: the call-in's fourth argument
			if (ours) Discharge(lua_toint(L, first));
			lua_pushboolean(L, !ours);
			return 1;
		}
		const int n = PassDoors::Answer(L, first, callin, {{"UnitCreated", LUnitCreated, {0, 1}}, {"UnitDestroyed", LUnitDestroyed, {0}},
			{"ProjectileCreated", LProjectileCreated, {0, 1, 2}}, {"ProjectileDestroyed", LProjectileDestroyed, {0}},   // DESIGN: the call-ins' arguments
			{"Explosion", LExplosion, {0, 1, 2, 3, 4, 5}}, {"UnitPreDamaged", LPassDamaged, {0, 3, 5, 6, 7}}});   // DESIGN: the call-ins' arguments
		Flush();
		return callin == "UnitPreDamaged" ? n : 0;
	}
	uint32_t SaveVersion() const override { return SH::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { SH::SaveShields(state, book, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version < SH::MIN_SAVE_VERSION || version > SH::SAVE_VERSION || SwitchMode() != Mode::On) return false;
		look.clear();   // look only: events of the run before the load
		bubbleOrig.clear();
		loadedSpheres.clear();
		shown = 0;
		if (!SH::LoadShields(state, book, static_cast<int32_t>(unitHandler.MaxUnits()), in, version)) return false;
		// DS-000104: a unit saved under its up bubble comes back wearing the sphere: StepOne gives it its own volume first
		const std::vector<int32_t> worn = SH::SphereWearers(state);
		loadedSpheres.insert(worn.begin(), worn.end());
		SH::Reannounce(state);   // DS-000188
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "UnitCreated", LUnitCreated);
		LuaPushRawNamedCFunc(L, "Adopt", LAdopt);
		LuaPushRawNamedCFunc(L, "UnitDestroyed", LUnitDestroyed);
		LuaPushRawNamedCFunc(L, "ProjectileCreated", LProjectileCreated);
		LuaPushRawNamedCFunc(L, "ProjectileDestroyed", LProjectileDestroyed);
		LuaPushRawNamedCFunc(L, "Explosion", LExplosion);
		LuaPushRawNamedCFunc(L, "GameFrame", LGameFrame);
		LuaPushRawNamedCFunc(L, "PreDamaged", LPreDamaged);
		LuaPushRawNamedCFunc(L, "Take", LTake);
		LuaPushRawNamedCFunc(L, "Hit", LHit);
		LuaPushRawNamedCFunc(L, "Blast", LBlast);
		LuaPushRawNamedCFunc(L, "Shelter", LShelter);
		LuaPushRawNamedCFunc(L, "Room", LRoom);
		LuaPushRawNamedCFunc(L, "TopUp", LTopUp);
		LuaPushRawNamedCFunc(L, "Inside", LInside);
		LuaPushRawNamedCFunc(L, "Overlap", LOverlap);
		LuaPushRawNamedCFunc(L, "Centre", LCentre);
		LuaPushRawNamedCFunc(L, "All", LAll);
		LuaPushRawNamedCFunc(L, "Get", LGet);
		LuaPushRawNamedCFunc(L, "Def", LDef);
		LuaPushRawNamedCFunc(L, "Set", LSet);
		LuaPushRawNamedCFunc(L, "SetDecayTime", LSetDecayTime);
		LuaPushRawNamedCFunc(L, "SetRules", LSetRules);
	}

private:
	void ReadDefs() {
		const int nu = unitDefHandler->NumUnitDefs();
		state.defs.assign(nu + 1, SH::ShieldDef{});
		state.hasDef.assign(nu + 1, false);
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud == nullptr) continue;
			const auto& cp = ud->customParams;
			const std::string* kind = Param(cp, "shd_kind");
			if (kind == nullptr) continue;
			SH::ShieldDef& d = state.defs[id];
			d.kind = SH::KindOf(*kind);
			d.max = ParamNumber(cp, "shd_max_health", 0);
			d.byUpgrade = ParamNumber(cp, "shd_by_upgrade", 0) > 0;
			d.radius = ParamNumber(cp, "shd_radius", 0) * elmosPerMu;
			d.height = ParamNumber(cp, "shd_center_height", 0) * elmosPerMu;
			d.sizeY = ParamNumber(cp, "pm_size_y", 0) * elmosPerMu;
			if (const std::string* hull = Param(cp, "shd_hull"); hull != nullptr && !Core::Projectiles::ParseHitLand(*hull, d.hull.half, d.hull.centre))
				LOG_L(L_WARNING, "[KT1] shields: %s: shd_hull is not six numbers: %s", ud->name.c_str(), hull->c_str());
			d.patchLife = ParamNumber(cp, "shd_patch_life", 0);
			d.decay = ParamNumber(cp, "shd_decay_time", NONE);
			d.regen = ParamNumber(cp, "shd_regen_rate", 0);
			d.assistMult = ParamNumber(cp, "shd_regen_assist_mult", -1);
			d.regenDelay = ParamNumber(cp, "shd_regen_delay", 0);
			d.recharge = ParamNumber(cp, "shd_recharge_time", NONE);
			d.drainRecharge = ParamNumber(cp, "shd_drain_recharge_time", 0);
			d.upkeep = ParamNumber(cp, "shd_upkeep_energy", 0);
			d.paidUpkeep = d.upkeep <= 0 && ParamNumber(cp, "eco_upkeep_energy", 0) > 0;
			d.structure = ud->IsImmobileUnit();
			if (const std::string* cu = Param(cp, "command_unit")) d.command = *cu == "1";
			d.spill = ParamNumber(cp, "shd_spill", NONE);
			if (const std::string* absorb = Param(cp, "shd_absorb")) d.absorb = ShieldsSide::ParseAbsorb(*absorb);
			const std::string* armour = Param(cp, "cmb_armour_class");
			if (armour == nullptr) armour = Param(cp, "armour_profile");
			d.armour = armour != nullptr ? *armour : std::string("unassigned");
			state.hasDef[id] = true;
		}
		// commander-shields-rest: a second tier an upgrade installs (shd_tier_*); its slot follows the unit defs, in def order
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud == nullptr || !state.hasDef[id]) continue;
			const auto& cp = ud->customParams;
			const std::string* gate = Param(cp, "shd_tier_gate");
			if (gate == nullptr || gate->empty()) continue;
			const SH::ShieldDef b = state.defs[id];   // a copy: AddTier grows state.defs
			const std::string* kind = Param(cp, "shd_tier_kind");   // deputy-enhancements: a tier of another kind (personal to bubble)
			SH::AddTier(state, id, *gate, ParamNumber(cp, "shd_tier_max_health", b.max), ParamNumber(cp, "shd_tier_regen_rate", b.regen),
				ParamNumber(cp, "shd_tier_regen_delay", b.regenDelay), ParamNumber(cp, "shd_tier_recharge_time", b.recharge),
				ParamNumber(cp, "shd_tier_drain_recharge_time", b.drainRecharge), ParamNumber(cp, "shd_tier_upkeep_energy", b.upkeep),
				ParamNumber(cp, "shd_tier_radius", b.radius / elmosPerMu) * elmosPerMu,
				kind != nullptr && !kind->empty() ? SH::KindOf(*kind) : b.kind,
				ParamNumber(cp, "shd_tier_center_height", b.height / elmosPerMu) * elmosPerMu);
		}
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		book.shots.assign(nw + 1, SH::ShotDef{});
		for (int id = 0; id < nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd == nullptr) continue;
			SH::ShotDef& w = book.shots[id];
			w.known = true;
			w.damage = wd->damages.Get(0);
			if (const std::string* dt = Param(wd->customParams, "damage_type")) w.dtype = *dt;
			const float aoe = wd->damages.damageAreaOfEffect;
			w.area = aoe > 1;
			w.radius = aoe;   // damageAreaOfEffect is already the radius (WeaponDef.cpp scales areaOfEffect by 0.5); the Lua's aoe / 2
			                  // halved it again, so R8's overlap rule (CMB-010-M) missed units the explosion reached
			w.artillery = Data::ParamIs(wd->customParams, "artillery", "1");
			w.beam = wd->type == "BeamLaser";
			if (const std::string* sd = Param(wd->customParams, "shield_damage")) w.shieldDamage = std::max(0.0f, std::strtof(sd->c_str(), nullptr));
		}
	}

	// Spring.ValidUnitID(id) and Spring.GetUnitAllyTeam(id) or nil
	static int32_t AllyOf(int32_t unit) {
		const CUnit* u = unit >= 0 ? unitHandler.GetUnit(unit) : nullptr;
		return u != nullptr ? u->allyteam : NONE;
	}

	bool ReturnLevel(int team) const {
		const CTeam* t = teamHandler.Team(team);
		if (t == nullptr) return true;
		return Core::Economy::EnergyReturn{returnRatio, returnLargeStore, returnAmount}.Reached(t->res.energy, t->resStorage.energy);
	}

	bool blastAmounts = false;   // the shots' area amounts are set (static defs: not saved)

	// not named GameFrame: that would override Rule::GameFrame, and the registry would run the step again beside the pass (every shield stepped twice a frame, CMB-009)
	void Step(int32_t f) {
		const Core::SimHost::EventBatch none;
		const SimContext c{f, Phase::FrameStart, Core::SimHost::IdRange::All(), none, false};
		if (!blastAmounts && KT1::Damage::Active()) {                  // the damage rule's defs: once it answers (CMB-010 R8)
			for (size_t id = 0; id < book.shots.size(); ++id)
				if (book.shots[id].area) book.shots[id].blast = KT1::Damage::FirstHitAmount(static_cast<int32_t>(id), book.shots[id].damage);
			blastAmounts = true;
		}
		book.Expire(f);
		book.Crossing(state, f, world, world);
		for (SH::Shield& s : state.shields) StepOne(c, s);
	}

	// a personal bubble's hit area is a sphere on its owner (CMB-011 variant): while up the owner's collision volume is
	// that sphere, radius d.radius centred d.height above its base; while down the saved original volume comes back.
	// A dome round the hull (shd_hull, the Czar) the same way: an ellipsoid that turns with the unit
	struct SavedVolume {
		CollisionVolume volume;
		float radius = 0, height = 0;
	};
	std::map<int32_t, SavedVolume> bubbleOrig;   // personal-bubble owners swapped to the sphere, by unit

	std::set<int32_t> loadedSpheres;   // units loaded with the sphere as their volume, until their first step

	// the unit's own volume, as CUnit::PreInit sets it
	static void OwnVolume(CUnit& u) {
		if (u.model == nullptr) return;
		quadField.RemoveUnit(&u);
		u.collisionVolume = u.unitDef->collisionVolume;
		u.collisionVolume.InitDefault(float4(u.model->radius, u.model->height, u.xsize * SQUARE_SIZE, u.zsize * SQUARE_SIZE));
		u.SetRadiusAndHeight(u.model);
		quadField.MovedUnit(&u);
	}

	void RestoreBubble(CUnit& u, int32_t unit) {
		const auto it = bubbleOrig.find(unit);
		if (it == bubbleOrig.end()) return;
		quadField.RemoveUnit(&u);   // as KT1Commander Box: out of the quads while the shape changes, back in after
		u.collisionVolume = it->second.volume;
		u.SetRadiusAndHeight(it->second.radius, it->second.height);
		quadField.MovedUnit(&u);
		bubbleOrig.erase(it);
	}

	void ReconcileBubble(CUnit& u, const SH::Shield& s, const SH::ShieldDef& d) {
		const bool hull = d.hull.Is();
		if (d.kind != SH::Kind::PersonalBubble && !hull) return;
		if (!s.up) { RestoreBubble(u, s.unit); return; }
		if (!(hull || d.radius > 0) || bubbleOrig.count(s.unit) != 0) return;
		SavedVolume saved;
		saved.volume = u.collisionVolume;
		saved.radius = u.radius;
		saved.height = u.height;
		bubbleOrig[s.unit] = saved;
		if (hull) {   // the unit keeps its radius and height: they are its model's, not the dome's
			const auto& [half, centre] = d.hull;
			quadField.RemoveUnit(&u);
			u.collisionVolume.InitShape(float3(half[0], half[1], half[2]) * 2.0f, float3(centre[0], centre[1], centre[2]) - u.relMidPos,
				CollisionVolume::COLVOL_TYPE_ELLIPSOID, CollisionVolume::COLVOL_HITTEST_CONT, CollisionVolume::COLVOL_AXIS_Z);
			quadField.MovedUnit(&u);
			return;
		}
		const float3 offset(0.0f, (u.pos.y + d.HitHeight()) - u.midPos.y, 0.0f);   // centred HitHeight above the base, wrt midPos
		quadField.RemoveUnit(&u);
		u.collisionVolume.InitShape(OnesVector * d.radius * 2.0f, offset, CollisionVolume::COLVOL_TYPE_SPHERE,
			CollisionVolume::COLVOL_HITTEST_CONT, CollisionVolume::COLVOL_AXIS_Z);
		u.SetRadiusAndHeight(d.radius, std::max(1.0f, d.HitHeight() + d.radius));
		quadField.MovedUnit(&u);
	}

	// state, upkeep, regeneration (CMB-009), then the rules params the HUD reads
	void StepOne(const SimContext& c, SH::Shield& s) {
		CUnit* u = unitHandler.GetUnit(s.unit);
		if (u == nullptr) return;   // (its UnitDestroyed takes the shield first)
		{	// commander-shields-rest: the tier its gate upgrade installs
			const SH::ShieldDef& b = state.defs[state.defs[s.def].base != NONE ? state.defs[s.def].base : s.def];
			if (b.tier != NONE) SH::SetTier(state, s, AbilitiesApi::Installed(u->id, b.tierGate));
		}
		const SH::ShieldDef& d = state.defs[s.def];
		if (!loadedSpheres.empty() && loadedSpheres.erase(s.unit) != 0) OwnVolume(*u);
		SH::StepInputs in;
		if (d.byUpgrade)   // 11-115: the shield an installed upgrade grants: up while granted and toggled on
			in.active = Toggles::Active() && Toggles::Allowed(u->id, Core::Toggles::Cap::Shield)
				&& Toggles::Working(u->id, Core::Toggles::Cap::Shield);
		else
			in.active = Toggles::Active() && Toggles::Test(u->id, Core::Toggles::Cap::Shield) ?
				Toggles::Working(u->id, Core::Toggles::Cap::Shield) : u->activated;
		in.active = in.active && !u->beingBuilt && !u->isDead;
		in.carried = u->GetTransporter() != nullptr && SH::OffWhenCarried(d.kind);   // shield-carried-personal
		in.upkeepRequested = d.upkeep > 0 || d.paidUpkeep;
		if (in.active && !in.carried && in.upkeepRequested) {
			if (d.upkeep > 0) Economy::Request(c, u->team, {0.0f, d.upkeep / static_cast<float>(state.stepsPerSecond)}, consumer, s.unit, 0);   // R2, R2b
			in.powerFraction = Economy::PowerFraction(c, u->team);
			in.depleted = Economy::StoreDepleted(c, u->team);
		}
		if (SH::NeedsReturnLevel(s, in)) in.returnLevel = ReturnLevel(u->team);
		SH::PruneOpened(s, world);
		SH::StepShield(state, s, c.frame, in);
		ReconcileBubble(*u, s, d);
		const int flick = s.decaying != NONE ? 1 : 0;
		SetParam(*u, "shield_health", s.health);   // hud_bars, hud_strip, hud_unitpanel
		SetParam(*u, "shield_up", s.up ? 1.0f : 0.0f);
		if (s.sentFlick != flick) { s.sentFlick = flick; SetParam(*u, "shield_flicker", static_cast<float>(flick)); }
		SH::SendState(state, s, c.frame);
	}

	static void SetParam(CSolidObject& object, const char* name, float value) {
		LuaRulesParams::Param& p = object.modParams[name];   // as Spring.SetUnitRulesParam writes them, { inlos = true }
		p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_INLOS;
		p.value.emplace<float>(value);
	}

	// the unit script's look events (ANM-004 v2 R5): the last LOOK_MAX per unit
	void AddLook(int32_t unit, const ShieldsApi::LookEvent& e) {
		constexpr size_t LOOK_MAX = 64;   // DESIGN: a script takes them every few frames
		if (unit < 0) return;
		std::vector<ShieldsApi::LookEvent>& q = look[unit];
		if (q.size() >= LOOK_MAX) q.erase(q.begin());
		q.push_back(e);
	}
	std::map<int32_t, std::vector<ShieldsApi::LookEvent>> look;

	// the notes' display events; the notes wait for Lua that takes them (development)
	void Flush() {
		Drain();
		if (taken) return;
		state.notes.clear();
		shown = 0;
	}

	// the notes not yet shown: their display events and the unit scripts' look events (the notes stay for Take or the frame's Flush)
	void Drain() {
		static const SH::ShieldDef NO_DEF;
		for (; shown < state.notes.size(); ++shown) {
			const SH::Note& n = state.notes[shown];
			const bool known = n.def >= 0 && static_cast<size_t>(n.def) < state.defs.size();
			ShieldsSide::Show(n, known ? state.defs[n.def] : NO_DEF);   // the look-only messages as display events
			if (n.kind == SH::NoteKind::Hit && n.hasPoint) AddLook(n.unit, {1, n.p[0], n.p[1], n.p[2], n.step});
			else if (n.kind == SH::NoteKind::Down) AddLook(n.unit, {n.reason == SH::Reason::Collapsed ? 3 : 2, 0, 0, 0, n.step});
		}
	}

	// the running rule for a synced caller, else nullptr
	static ShieldsRule* Self(lua_State* L) {
		ShieldsRule* r = static_cast<ShieldsRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static int32_t IdOr(lua_State* L, int i) { return lua_isnumber(L, i) ? lua_toint(L, i) : NONE; }

	void RegisterShield(int unit, int def) {
		const CUnit* u = unitHandler.GetUnit(unit);
		state.UnitCreated(unit, def, u != nullptr && u->beingBuilt);
	}
	static int LUnitCreated(lua_State* L) {
		if (ShieldsRule* r = Self(L)) {
			r->look.erase(luaL_checkint(L, 1));   // an id that is reused starts without the last unit's look events
			r->RegisterShield(luaL_checkint(L, 1), luaL_checkint(L, 2));
			if (r->state.Find(luaL_checkint(L, 1)) != nullptr) AddButton(luaL_checkint(L, 1));
		}
		return 0;
	}

	static void AddButton(int unit) {
		CUnit* u = Doors::Unit(unit);
		if (u == nullptr) return;
		SCommandDescription c;
		c.id = CMD_DISCHARGE;
		c.type = CMDTYPE_ICON;
		c.name = "Discharge shield";
		c.action = "shielddischarge";
		c.tooltip = "Empty the shield now so that it recharges from the start";
		Doors::InsertDesc(*u, c);
	}

	static int LAdopt(lua_State* L) {
		ShieldsRule* r = Self(L);
		const int unit = luaL_checkint(L, 1);
		if (r != nullptr && r->state.Find(unit) == nullptr) r->RegisterShield(unit, luaL_checkint(L, 2));
		return 0;
	}

	// whether notes wait for Take
	static int Pending(lua_State* L, const ShieldsRule* r) {
		lua_pushboolean(L, r != nullptr && !r->state.notes.empty());
		return 1;
	}

	static int LUnitDestroyed(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r != nullptr) {
			const int32_t unit = luaL_checkint(L, 1);
			if (CUnit* u = unitHandler.GetUnit(unit)) r->RestoreBubble(*u, unit);   // best effort: the unit is going
			r->loadedSpheres.erase(unit);
			r->state.UnitDestroyed(unit, gs->frameNum);
			r->look.erase(unit);
		}
		return Pending(L, r);
	}

	static int LProjectileCreated(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		const int32_t owner = IdOr(L, 2);
		r->book.Created(r->state, luaL_checkint(L, 1), owner, AllyOf(owner), luaL_checkint(L, 3), r->world, r->world);
		return 0;
	}

	static int LProjectileDestroyed(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r != nullptr) r->book.Destroyed(r->state, luaL_checkint(L, 1), gs->frameNum, r->world, r->world);
		return Pending(L, r);
	}

	static int LExplosion(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		const float p[3] = {luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4)};
		const int32_t owner = IdOr(L, 5);
		r->book.Exploded(r->state, luaL_checkint(L, 1), p, owner, AllyOf(owner), IdOr(L, 6), gs->frameNum, r->world);
		return Pending(L, r);
	}

	static int LGameFrame(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		const ScopedTimer timer(hashString(r->TimerName().c_str()));
		r->Step(luaL_checkint(L, 1));
		return Pending(L, r);
	}

	static int LPreDamaged(lua_State* L) {
		ShieldsRule* r = Self(L);
		float damage = luaL_checkfloat(L, 2);
		bool stopped = false;
		if (r != nullptr) {
			SH::ShieldBook::Hit h;
			h.unit = luaL_checkint(L, 1);
			h.weapon = IdOr(L, 3);
			h.projectile = IdOr(L, 4);
			h.attacker = IdOr(L, 5);
			const CUnit* u = unitHandler.GetUnit(h.unit);
			h.carrier = (u != nullptr && u->transporter != nullptr) ? u->transporter->id : NONE;
			damage = r->book.PreDamaged(r->state, h, damage, gs->frameNum, stopped, r->world, r->world);
		}
		lua_pushnumber(L, damage);
		lua_pushboolean(L, stopped);
		lua_pushboolean(L, r != nullptr && !r->state.notes.empty());
		return 3;
	}

	// UnitPreDamaged's answer: the damage, and no impulse from a stopped shot
	static int LPassDamaged(lua_State* L) {
		LPreDamaged(L);
		const bool stopped = lua_toboolean(L, -2);
		lua_pop(L, 2);   // DESIGN: the two flags
		if (!stopped) return 1;
		lua_pushnumber(L, 0);
		return 2;
	}

	static void Field(lua_State* L, const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}
	static void Field(lua_State* L, const char* key, const char* v) {
		lua_pushstring(L, v);
		lua_setfield(L, -2, key);
	}

	void PushNote(lua_State* L, const SH::Note& n) const {
		using K = SH::NoteKind;
		int at = 0;
		const auto num = [L, &at](float v) { lua_pushnumber(L, v); lua_rawseti(L, -2, ++at); };
		const auto str = [L, &at](const char* v) { lua_pushstring(L, v); lua_rawseti(L, -2, ++at); };
		lua_newtable(L);
		if (n.kind == K::MsgHit) {
			str("shield_hit");
			num(static_cast<float>(n.unit));
			for (const float v : n.p) num(v);
			num(n.amount);
			if (state.Find(n.unit) == nullptr || (state.defs[n.def].kind != SH::Kind::Personal && state.defs[n.def].kind != SH::Kind::PersonalBubble && state.defs[n.def].kind != SH::Kind::Czar) || n.weapon != NONE) num(static_cast<float>(n.weapon));
		} else if (n.kind == K::MsgState || n.kind == K::MsgGone) {
			const bool gone = n.kind == K::MsgGone;
			const SH::ShieldDef& d = state.defs[n.def];
			str("shield_state");
			num(static_cast<float>(n.unit));
			num(gone ? static_cast<float>(GONE_SENT) : (n.direct ? 1.0f : 0.0f));
			num(gone ? 0.0f : n.amount);
			str(KindName(d.kind));
			num(gone ? 0.0f : d.radius);
			num(gone ? 0.0f : d.height);
			str(gone ? "gone" : (n.direct ? "up" : ReasonName(n.reason)));
		}
		if (at > 0) {
			lua_pushboolean(L, true);
			lua_setfield(L, -2, "msg");
			return;
		}
		const char* event = "down";
		switch (n.kind) {
			case K::Hit: event = "hit"; break;
			case K::Spill: event = "spill"; break;
			case K::Full: case K::TopUpFull: event = "full"; break;
			case K::Decay: event = "decay"; break;
			case K::DecayEnd: event = "decay_end"; break;
			case K::Up: event = "up"; break;
			default: break;
		}
		Field(L, "unit", static_cast<float>(n.unit));
		Field(L, "frame", static_cast<float>(n.step));
		Field(L, "event", event);
		if (n.kind == K::Down) Field(L, "reason", ReasonName(n.reason));
		if (n.kind == K::TopUpFull) Field(L, "by", "topup");
		if (n.kind == K::Hit || n.kind == K::Spill) Field(L, "amount", n.amount);
		if (n.kind != K::Full && n.kind != K::TopUpFull) Field(L, "health", n.health);
		if (n.hasDirect) { lua_pushboolean(L, n.direct); lua_setfield(L, -2, "direct"); }
		if (n.hasPoint) { Field(L, "x", n.p[0]); Field(L, "y", n.p[1]); Field(L, "z", n.p[2]); }
	}

	static int LTake(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		r->Flush();
		r->taken = true;
		lua_newtable(L);
		int at = 0;
		for (const SH::Note& n : r->state.notes) {
			r->PushNote(L, n);
			lua_rawseti(L, -2, ++at);
		}
		r->state.notes.clear();
		r->shown = 0;
		return 1;
	}

	static int LHit(lua_State* L) {
		ShieldsRule* r = Self(L);
		const float amount = luaL_checkfloat(L, 2);
		if (r == nullptr) { lua_pushnumber(L, amount); return 1; }
		const bool at = lua_isnumber(L, 6) && lua_isnumber(L, 7) && lua_isnumber(L, 8);   // DESIGN: the gadget's arguments
		const float p[3] = {lua_tofloat(L, 6), lua_tofloat(L, 7), lua_tofloat(L, 8)};
		lua_pushnumber(L, SH::Hit(r->state, luaL_checkint(L, 1), amount, luaL_optstring(L, 3, "ordinary"), lua_toboolean(L, 4),
			IdOr(L, 5), gs->frameNum, r->world, at ? p : nullptr, IdOr(L, 9)));
		return 1;
	}

	static int LBlast(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		const int32_t seq = ++r->book.blastSeq;
		const float p[3] = {luaL_checkfloat(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3)};
		r->book.NewBlast(r->state, {SH::BlastKey::Called, seq, 0, 0}, p, luaL_checkfloat(L, 4), luaL_checkfloat(L, 5),
			luaL_optstring(L, 6, "ordinary"), IdOr(L, 7), IdOr(L, 8), gs->frameNum, r->world);
		lua_pushnumber(L, seq);
		return 1;
	}

	// ShieldsApi.h
public:
	static ShieldsRule* Live() {
		ShieldsRule* r = static_cast<ShieldsRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled()) ? r : nullptr;
	}
	bool NativeSheltered(int32_t unit, const float (&p)[3]) {
		return std::any_of(state.shields.begin(), state.shields.end(), [&](const SH::Shield& s) {
			return s.unit != unit && s.up && state.defs[s.def].kind == SH::Kind::Bubble && state.defs[s.def].radius > 0 && SH::Inside(state, s.unit, p[0], p[1], p[2], world); });
	}
	float NativeBubbleMax(int32_t unit) const {
		const SH::Shield* s = state.Find(unit);
		return s != nullptr && s->up && state.defs[s->def].kind == SH::Kind::Bubble ? state.defs[s->def].max : 0.0f;
	}
	bool NativeBubbleDown(int32_t unit) const {
		const SH::Shield* s = state.Find(unit);
		return s != nullptr && !s->up && state.defs[s->def].kind == SH::Kind::Bubble;
	}
	float NativePersonal(int32_t unit) {
		const SH::Shield* s = state.Find(unit);
		return s != nullptr && s->up && state.defs[s->def].kind != SH::Kind::Bubble ? s->health : 0.0f;
	}
	int32_t NativeBlast(const float (&p)[3], float radius, float damage, int32_t ally, int32_t owner, const char* kind, float vsStructure, float vsCommand) {
		const int32_t seq = ++book.blastSeq;
		book.NewBlast(state, {SH::BlastKey::Called, seq, 0, 0}, p, radius, damage, kind, ally, owner, gs->frameNum, world, SH::NONE, vsStructure, vsCommand);
		return seq;
	}
	void NativeBurstAt(int32_t projectile, float (&p)[3]) { book.BurstAt(state, projectile, gs->frameNum, world, p); }
	int32_t NativeRing(const float (&p)[3], float inner, float radius, float damage, int32_t ally, int32_t owner) {
		const int32_t seq = ++book.blastSeq;
		book.NewRing(state, {SH::BlastKey::Called, seq, 0, 0}, p, inner, radius, damage, "ordinary", ally, owner, gs->frameNum, world);
		return seq;
	}
	bool NativeRoom(int32_t unit, float& room, float& max, float* perWork) const {
		if (!SH::Room(state, unit, room, max)) return false;
		if (perWork != nullptr) *perWork = state.defs[state.Find(unit)->def].AssistPerWork();
		return true;
	}
	float NativeFraction(int32_t unit) const {
		const SH::Shield* s = state.Find(unit);
		if (s == nullptr || s->def < 0 || static_cast<size_t>(s->def) >= state.defs.size() || !(state.defs[s->def].max > 0)) return 1.0f;
		return s->health / state.defs[s->def].max;
	}
	void NativeTakeLook(int32_t unit, std::vector<ShieldsApi::LookEvent>& out) {
		Drain();
		const auto it = look.find(unit);
		if (it == look.end()) return;
		out.swap(it->second);
		look.erase(it);
	}
	void NativeNuclear(bool on) { book.nuclear = on; }
	void NativeCargoOpen(bool on) { book.cargoOpen += on ? 1 : -1; }
	bool NativeMissileStop(const float (&prev)[2], const float (&at)[2], int32_t ally, int32_t owner, float damage, const float* heights) {
		return book.MissileStop(state, prev, at, ally, owner, damage, gs->frameNum, world, heights);
	}
	// PORT08-2026-12-11: the first enemy bubble the falling unit is inside takes its crash damage, up to a share of its max
	float NativeCrashHit(int32_t unit, const float (&p)[3], float damage) {
		for (const SH::Shield& s : state.shields) {
			const SH::ShieldDef& d = state.defs[s.def];
			if (s.unit == unit || !s.up || d.kind != SH::Kind::Bubble || !(d.radius > 0) || world.TeamsAllied(unit, s.unit)) continue;
			if (!SH::Inside(state, s.unit, p[0], p[1], p[2], world)) continue;
			const float take = SH::CrashShieldTake(damage, d.max);   // DS-000022: 20% of max, as FAF
			const float before = s.health;
			SH::Hit(state, s.unit, take, "", false, unit, gs->frameNum, world);
			const SH::Shield* after = state.Find(s.unit);
			// the health the shield actually lost (it cannot absorb more than it has): the share the wreck is charged
			return (after != nullptr) ? std::min(take, std::max(0.0f, before - after->health)) : take;
		}
		return 0;
	}
	// MOV-014: the first enemy bubble surface the falling unit's step (prev to pos) crosses takes the same
	// share; the surface point and its outward normal are returned for the bounce. Inside is not a crossing:
	// that strike is NativeCrashHit's
	float NativeCrashBounce(int32_t unit, const float (&prev)[3], const float (&pos)[3], float damage, float (&surface)[3], float (&normal)[3]) {
		if (!(damage > 0)) return 0;   // nothing left to transfer: no hit on the shield (Absorb would still reset its regen)
		float dir[3];
		for (int i = 0; i < 3; ++i) dir[i] = pos[i] - prev[i];
		const float a = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
		if (!(a > 0)) return 0;
		int32_t best = NONE;
		float bestT = 2.0f, bestSurface[3] = {}, bestCentre[3] = {}, bestRadius = 0;
		for (size_t si = 0; si < state.shields.size(); ++si) {
			const SH::Shield& s = state.shields[si];
			const SH::ShieldDef& d = state.defs[s.def];
			if (s.unit == unit || !s.up || d.kind != SH::Kind::Bubble || !(d.radius > 0) || world.TeamsAllied(unit, s.unit)) continue;
			float c[3];
			if (!SH::Centre(state, s, world, c)) continue;
			float f[3];
			for (int i = 0; i < 3; ++i) f[i] = prev[i] - c[i];
			const float cc = f[0] * f[0] + f[1] * f[1] + f[2] * f[2] - d.radius * d.radius;
			if (!(cc > 0)) continue;   // already inside: the inside strike, not a crossing
			const float b = 2.0f * (f[0] * dir[0] + f[1] * dir[1] + f[2] * dir[2]);
			const float disc = b * b - 4.0f * a * cc;
			if (disc < 0) continue;
			const float t = (-b - std::sqrt(disc)) / (2.0f * a);   // the entry t of |prev + t dir - centre| = radius
			if (!(t >= 0 && t <= 1) || t >= bestT) continue;
			best = static_cast<int32_t>(si);
			bestT = t;
			bestRadius = d.radius;
			for (int i = 0; i < 3; ++i) {
				bestCentre[i] = c[i];
				bestSurface[i] = prev[i] + t * dir[i];
			}
		}
		if (best == NONE) return 0;
		const SH::Shield& s = state.shields[best];
		const SH::ShieldDef& d = state.defs[s.def];
		for (int i = 0; i < 3; ++i) {
			surface[i] = bestSurface[i];
			normal[i] = (bestSurface[i] - bestCentre[i]) / bestRadius;
		}
		const float take = SH::CrashShieldTake(damage, d.max);   // DS-000022: 20% of max, as FAF
		if (take > 0) SH::Hit(state, s.unit, take, "", false, unit, gs->frameNum, world, surface);
		return take;
	}
	// CMB-009 v4 R9: the nearest up bubble on the beam segment takes the pulse; the stop distance, or -1
	float NativeBeamStop(int32_t weaponDef, int32_t attacker, bool collideFriendly, const float (&from)[3], const float (&dir)[3], float len) {
		const SH::ShotDef* w = book.Shot(weaponDef);
		if (w == nullptr) return -1.0f;
		SH::ShieldBook::BeamHit hit;
		if (!book.BeamStop(state, weaponDef, *w, attacker, collideFriendly, from, dir, len, gs->frameNum, world, hit)) return -1.0f;
		Fx::ShieldStruck(weaponDef, attacker, float3(hit.point[0], hit.point[1], hit.point[2]), float3(dir[0], dir[1], dir[2]));   // DESIGN: x, y, z
		return hit.dist;
	}
	// PORT08-2026-12-11: a raised or switched-off shield is emptied and starts its recharge
	void Discharge(int32_t unit) {
		SH::Shield* s = state.Find(unit);
		if (s == nullptr || !(s->up || s->reason == SH::Reason::Off || s->reason == SH::Reason::Building)) return;
		SH::Collapse(state, *s, gs->frameNum);
		Flush();
	}
	void NativeSetFraction(int32_t unit, float share) {
		SH::Shield* s = state.Find(unit);
		if (s == nullptr || s->def < 0 || static_cast<size_t>(s->def) >= state.defs.size()) return;
		s->health = share * state.defs[s->def].max;
	}
	float NativeTopUp(int32_t unit, float amount) { return SH::TopUp(state, unit, amount, gs->frameNum); }
	float NativeShelter(int32_t blast, int32_t unit, float damage) { return book.ShelterCalled(state, blast, unit, damage, world); }
	float NativeShelterAt(int32_t blast, const float (&p)[3], float damage) { return book.ShelterCalledAt(state, blast, p, damage, world); }
	void NativeFollowUp(int32_t weapon, const float (&p)[3], float radius, float amount, int32_t owner) {
		book.FollowUp(state, weapon, p, radius, amount, owner, AllyOf(owner), gs->frameNum, world);
	}

private:
	static int LShelter(lua_State* L) {
		ShieldsRule* r = Self(L);
		const float damage = luaL_checkfloat(L, 3);
		const bool known = r != nullptr && lua_isnumber(L, 1);
		lua_pushnumber(L, known ? r->book.ShelterCalled(r->state, lua_toint(L, 1), luaL_checkint(L, 2), damage, r->world) : damage);
		return 1;
	}

	static int LRoom(lua_State* L) {
		ShieldsRule* r = Self(L);
		float room = 0, max = 0;
		if (r == nullptr || !SH::Room(r->state, luaL_checkint(L, 1), room, max)) return 0;
		lua_pushnumber(L, room);
		lua_pushnumber(L, max);
		return 2;
	}

	static int LTopUp(lua_State* L) {
		ShieldsRule* r = Self(L);
		const bool asked = r != nullptr && lua_isnumber(L, 2);
		lua_pushnumber(L, asked ? SH::TopUp(r->state, luaL_checkint(L, 1), lua_tofloat(L, 2), gs->frameNum) : 0.0f);
		return 1;
	}

	static int LInside(lua_State* L) {
		ShieldsRule* r = Self(L);
		lua_pushboolean(L, r != nullptr && SH::Inside(r->state, luaL_checkint(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3),
			luaL_checkfloat(L, 4), r->world));
		return 1;
	}

	static int LOverlap(lua_State* L) {
		ShieldsRule* r = Self(L);
		lua_pushboolean(L, r != nullptr && SH::Overlap(r->state, luaL_checkint(L, 1), luaL_checkint(L, 2), r->world));
		return 1;
	}

	static int LCentre(lua_State* L) {
		ShieldsRule* r = Self(L);
		const SH::Shield* s = r != nullptr ? r->state.Find(luaL_checkint(L, 1)) : nullptr;
		float c[3];
		if (s == nullptr || !SH::Centre(r->state, *s, r->world, c)) return 0;
		lua_pushnumber(L, c[0]);
		lua_pushnumber(L, c[1]);
		lua_pushnumber(L, c[2]);
		return 3;
	}

	static int LAll(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		int at = 0;
		for (const SH::Shield& s : r->state.shields) {
			lua_pushnumber(L, s.unit);
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	static int LGet(lua_State* L) {
		ShieldsRule* r = Self(L);
		const SH::Shield* s = (r != nullptr && lua_isnumber(L, 1)) ? r->state.Find(lua_toint(L, 1)) : nullptr;
		if (s == nullptr) return 0;
		lua_pushnumber(L, s->health);
		lua_pushboolean(L, s->up);
		lua_pushnumber(L, s->regenAt);
		lua_pushstring(L, ReasonName(s->reason));
		return 4;
	}

	static int LDef(lua_State* L) {
		ShieldsRule* r = Self(L);
		const int id = luaL_checkint(L, 1);
		if (r == nullptr || id < 0 || static_cast<size_t>(id) >= r->state.hasDef.size() || !r->state.hasDef[id]) return 0;
		const SH::ShieldDef& d = r->state.defs[id];
		lua_pushstring(L, KindName(d.kind));
		lua_pushnumber(L, d.max);
		lua_pushnumber(L, d.radius);
		lua_pushnumber(L, d.height);
		return 4;
	}

	// a unit script or a test that writes a shield's state (GG.Shields.shields[u].up = false)
	static int LSet(lua_State* L) {
		ShieldsRule* r = Self(L);
		SH::Shield* s = r != nullptr ? r->state.Find(luaL_checkint(L, 1)) : nullptr;
		if (s == nullptr) return 0;
		const std::string key = luaL_checkstring(L, 2);
		if (key == "health") s->health = luaL_checkfloat(L, 3);
		else if (key == "regenAt") s->regenAt = luaL_checkint(L, 3);
		else if (key == "up") s->up = lua_toboolean(L, 3);
		else if (key == "collapsed") s->collapsed = lua_toboolean(L, 3);
		else if (key == "short") s->shortage = lua_toboolean(L, 3);
		else if (key == "wantOn") s->wantOn = lua_toboolean(L, 3);
		else if (key == "upAt") s->upAt = lua_isnumber(L, 3) ? lua_toint(L, 3) : NONE;            // nil: not set
		else if (key == "decaying") s->decaying = lua_isnumber(L, 3) ? lua_toint(L, 3) : NONE;   // nil: not decaying
		else if (key == "reason") {
			const std::string v = lua_isstring(L, 3) ? lua_tostring(L, 3) : "";
			s->reason = v == "collapsed" ? SH::Reason::Collapsed : v == "carried" ? SH::Reason::Carried
			          : v == "drained" ? SH::Reason::Drained : v == "off" ? SH::Reason::Off : SH::Reason::None;
		}
		else luaL_error(L, "KT1.Shields.Set: no field %s", key.c_str());
		return 0;
	}

	static int LSetDecayTime(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r != nullptr) r->state.values.decayOverride = lua_isnumber(L, 1) ? lua_tofloat(L, 1) : static_cast<float>(NONE);
		return 0;
	}

	static int LSetRules(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		r->state.values.spillDefault = luaL_checkfloat(L, 1);
		r->state.values.rechargeDefault = luaL_checkfloat(L, 2);
		r->returnRatio = luaL_checkfloat(L, 3);
		r->returnLargeStore = luaL_optfloat(L, 4, NONE);
		r->returnAmount = luaL_optfloat(L, 5, NONE);
		return 0;
	}

	float elmosPerMu = 0, returnRatio = 0, returnLargeStore = NONE, returnAmount = NONE;
	SH::ShieldState state;
	SH::ShieldBook book;
	ShieldsSide::EngineWorld world;
	Economy::ConsumerId consumer = 0;
	size_t shown = 0;         // the notes whose display events are sent
	bool taken = false;       // Lua takes the notes (development)
};

} // namespace

// ORDER: 4710, after Economy (4620), whose consumer it is
namespace ShieldsApi {
bool Active() { return ShieldsRule::Live() != nullptr; }
float Fraction(int32_t unit) { return Active() ? ShieldsRule::Live()->NativeFraction(unit) : 1.0f; }
void TakeLook(int32_t unit, std::vector<LookEvent>& out) {
	out.clear();
	if (Active()) ShieldsRule::Live()->NativeTakeLook(unit, out);
}
int32_t Blast(const float (&pos)[3], float radius, float damage, int32_t allyTeam, int32_t owner, const char* kind, float vsStructure, float vsCommand) {
	ShieldsRule* r = ShieldsRule::Live();
	return r != nullptr ? r->NativeBlast(pos, radius, damage, allyTeam, owner, kind, vsStructure, vsCommand) : 0;
}
void BurstAt(int32_t projectile, float (&pos)[3]) { if (Active()) ShieldsRule::Live()->NativeBurstAt(projectile, pos); }
int32_t Ring(const float (&pos)[3], float inner, float radius, float damage, int32_t allyTeam, int32_t owner) {
	return Active() ? ShieldsRule::Live()->NativeRing(pos, inner, radius, damage, allyTeam, owner) : 0;
}
void Nuclear(bool on) { if (Active()) ShieldsRule::Live()->NativeNuclear(on); }
void CargoOpen(bool on) { if (Active()) ShieldsRule::Live()->NativeCargoOpen(on); }
bool MissileStop(const float (&prev)[2], const float (&at)[2], int32_t allyTeam, int32_t owner, float damage, const float* heights) {
	return Active() && ShieldsRule::Live()->NativeMissileStop(prev, at, allyTeam, owner, damage, heights);
}
float Shelter(int32_t blast, int32_t unit, float damage) { return Active() ? ShieldsRule::Live()->NativeShelter(blast, unit, damage) : damage; }
float ShelterAt(int32_t blast, const float (&pos)[3], float damage) { return Active() ? ShieldsRule::Live()->NativeShelterAt(blast, pos, damage) : damage; }
void FollowUp(int32_t weaponDef, const float (&pos)[3], float radius, float amount, int32_t owner) {
	if (ShieldsRule* r = ShieldsRule::Live()) r->NativeFollowUp(weaponDef, pos, radius, amount, owner);
}
bool Sheltered(int32_t unit, const float (&pos)[3]) { return Active() && ShieldsRule::Live()->NativeSheltered(unit, pos); }
float CrashHit(int32_t unit, const float (&pos)[3], float damage) { return Active() ? ShieldsRule::Live()->NativeCrashHit(unit, pos, damage) : 0.0f; }
float CrashBounce(int32_t unit, const float (&prev)[3], const float (&pos)[3], float damage, float (&surface)[3], float (&normal)[3]) {
	return Active() ? ShieldsRule::Live()->NativeCrashBounce(unit, prev, pos, damage, surface, normal) : 0.0f;
}
float BeamStop(int32_t weaponDef, int32_t attacker, bool collideFriendly, const float (&from)[3], const float (&dir)[3], float len) {
	return Active() ? ShieldsRule::Live()->NativeBeamStop(weaponDef, attacker, collideFriendly, from, dir, len) : -1.0f;
}
float BubbleMax(int32_t unit) { return Active() ? ShieldsRule::Live()->NativeBubbleMax(unit) : 0.0f; }
bool BubbleDown(int32_t unit) { return Active() && ShieldsRule::Live()->NativeBubbleDown(unit); }
float PersonalHealth(int32_t unit) { return Active() ? ShieldsRule::Live()->NativePersonal(unit) : 0.0f; }
bool Room(int32_t unit, float& room, float& max, float* perWork) { return Active() && ShieldsRule::Live()->NativeRoom(unit, room, max, perWork); }
float TopUp(int32_t unit, float amount) { return Active() ? ShieldsRule::Live()->NativeTopUp(unit, amount) : 0.0f; }
void SetFraction(int32_t unit, float share) { if (Active()) ShieldsRule::Live()->NativeSetFraction(unit, share); }
} // namespace ShieldsApi

KT1_REGISTER_SYSTEM(Shields, 4710, ShieldsRule)

} // namespace KT1
