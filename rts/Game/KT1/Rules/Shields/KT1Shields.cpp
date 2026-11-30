/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Shields (version 1). Bubble, personal, transport and anti-artillery shields: absorbing, spill, collapse,
// recharge, regeneration, upkeep and decay, area hits under bubbles (LUA-FREE S22, COMBAT §10).
//
// Replaces:   LuaRules/Gadgets/cmb_shields.lua (it runs when this rule is off or in check mode; it calls KT1.StandDown)
// Switch:     mod option kt1_shields = 0 (default) / 1 / check; family combat
// Config:     data/kt1/shields.json (ShieldsConfig.h: the shd section of cmb_values.lua and the gadget's constants)
// Needs:      Economy on (the upkeep is a share consumer, ECO-003 v6) and Damage on (the armour multiplier, CMB-007), when on
// Unit data:  customParams shd_kind, shd_max_health, shd_radius (map units), shd_center_height, shd_decay_time,
//             shd_regen_rate, shd_regen_delay, shd_recharge_time, shd_drain_recharge_time, shd_upkeep_energy, shd_absorb
//             ("type:mult,..."), shd_spill, cmb_armour_class / armour_profile; per weapon damages[0], damage_type, the area
//             of effect, customParams artillery, BeamLaser
// Phases:     FrameStart (the Lua's GameFrame at layer -5): blast expiry, the new units, projectiles crossing into
//             bubbles (ascending projectile id, shields ascending unit id), then each shield's state step
// Hooks:      SimHooks ProjectileCreated, ProjectileDestroyed, Explosion and UnitDestroyed (inside the call, order 5,
//             after Damage's 0: the Lua layer -5 after -10 and -9); AllowChain PreDamage order 5
// State:      Core/Shields/ShieldState.h per shield; flights, blasts and the blasts by shooter here
// Writes:     DeleteProjectile (a stopped shot), unit rules params shield_health, shield_up, shield_flicker (in LOS),
//             the upkeep request. Check mode writes none of them.
// Check:      the Lua decides. Per step and shield: Check::Native "health" and "up" (unit id); the PreDamage chain compares
//             cmb_shields' UnitPreDamaged answer (AllowChain.h)
// Lua (synced handles only), the bridge GG.Shields of kt1_combat_bridge.lua reads them while the rule is on:
//   Spring.KT1.Shields.Hit(u, amount, dtype, direct, attacker)   -> passed
//   Spring.KT1.Shields.Blast(x, y, z, r, amount, dtype, ally, attacker) -> handle;  .Shelter(handle, u, damage) -> damage
//   .Room(u) -> room, max | nothing; .TopUp(u, amount) -> added; .Inside(u, x, y, z), .Overlap(a, b) -> bool;
//   .Centre(u) -> x, y, z; .Get(u) -> health, up, max; .SetDecayTime(t) (tests; nil clears)
// Not here yet: fx_shields.lua's look-only messages, the test log GG.Shields.log, the saved state (Persist Unknown).
// Determinism: flights ascending projectile id; shields ascending unit id (C-PRJ-6: inside filled in that order); blast
//             keys of three kinds kept apart (C-PRJ-3); units in a sphere in the engine's quad order, as the Lua's.
// Doc:        game-build docs/engine/rules/shields.md

#include "ShieldsConfig.h"
#include "ShieldsWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Game/GameHelper.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace SH = Core::Shields;
using ShieldsSide::EngineWorld;
using ShieldsSide::NumberOr;
using ShieldsSide::Param;
using ShieldsSide::ParseAbsorb;
using Params = ShieldsSide::Params;
using Core::SimHost::Event;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;

constexpr const char* NAME = "Shields";
constexpr int32_t NONE = SH::NONE;
constexpr int HOOK_ORDER = 5;   // DESIGN: after Damage's 0 (the Lua layers -10, -9), as cmb_shields' layer -5

struct WeaponInfo {
	bool known = false;
	float damage = 0;
	std::string dtype = "kinetic";
	bool area = false;
	float radius = 0;
	bool artillery = false;
	bool beam = false;
};

struct Flight {
	int32_t weapon = NONE;
	int32_t ally = NONE;
	int32_t attacker = NONE;
	std::vector<std::pair<int32_t, bool>> inside;   // ascending shield unit
	float lx = 0, ly = 0, lz = 0;
	bool stopped = false;
	bool Inside(int32_t u) const {
		const auto it = std::lower_bound(inside.begin(), inside.end(), std::make_pair(u, false),
			[](const auto& a, const auto& b) { return a.first < b.first; });
		return it != inside.end() && it->first == u && it->second;
	}
	void SetInside(int32_t u, bool v) {
		auto it = std::lower_bound(inside.begin(), inside.end(), std::make_pair(u, false),
			[](const auto& a, const auto& b) { return a.first < b.first; });
		if (it != inside.end() && it->first == u) it->second = v;
		else inside.insert(it, {u, v});
	}
};

// C-PRJ-3: a projectile id, "x<n>" for Blast, or "e<wd>:<owner>:<frame>"
struct BlastKey {
	enum Kind : uint8_t { Projectile, Called, Exploded } kind = Projectile;
	int32_t a = 0, b = 0, c = 0;
	bool operator<(const BlastKey& o) const { return std::tie(kind, a, b, c) < std::tie(o.kind, o.a, o.b, o.c); }
};

struct StoredBlast {
	SH::Blast blast;
	int32_t frame = 0;
};

class ShieldsRule : public Rule {
public:
	ShieldsRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_shields.lua", false, true}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("spill_fraction_default", config.spillFractionDefault);
		v.Add("recharge_time_default", config.rechargeTimeDefault);
		v.Add("decay_time", config.decayTime);
		v.Add("energy_return_ratio", config.energyReturnRatio);
		v.Add("energy_return_large_store", config.energyReturnLargeStore);
		v.Add("energy_return_amount", config.energyReturnAmount);
	}

	void Start() override {
		if (SwitchMode() == Mode::On) {
			for (const char* need : {"Economy", "Damage"}) {
				const Rule* r = Registry::Get().Find(need);
				if (r == nullptr || r->SwitchMode() != Mode::On) {
					LOG_L(L_FATAL, "[KT1] kt1_shields needs kt1_%s on (COMBAT §10)", need[0] == 'E' ? "economy" : "damage");
					std::abort();
				}
			}
		}
		state.stepsPerSecond = Core::Rate::StepsPerSecond();
		state.values.rechargeDefault = config.rechargeTimeDefault;
		state.values.spillDefault = config.spillFractionDefault;
		state.values.decayDefault = config.decayTime;
		keepSteps = state.Steps(config.blastKeepS);
		ReadDefs();
		consumer = Economy::AddConsumer(NAME, this, [](void*, const SimContext&, int, uint32_t, float) {});
		for (int id = 0; id < static_cast<int>(unitHandler.MaxUnits()); ++id) {   // units made before the rule (start units)
			const CUnit* u = unitHandler.GetUnit(id);
			if (u != nullptr && !u->isDead) state.UnitCreated(id, u->unitDef->id);
		}
		RegisterPhases();
		RegisterHooks();
		live = this;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Hit", LHit);
		LuaPushRawNamedCFunc(L, "Blast", LBlast);
		LuaPushRawNamedCFunc(L, "Shelter", LShelter);
		LuaPushRawNamedCFunc(L, "Room", LRoom);
		LuaPushRawNamedCFunc(L, "TopUp", LTopUp);
		LuaPushRawNamedCFunc(L, "Inside", LInside);
		LuaPushRawNamedCFunc(L, "Overlap", LOverlap);
		LuaPushRawNamedCFunc(L, "Centre", LCentre);
		LuaPushRawNamedCFunc(L, "Get", LGet);
		LuaPushRawNamedCFunc(L, "SetDecayTime", LSetDecayTime);
	}

private:
	void ReadDefs() {
		const int nu = unitDefHandler->NumUnitDefs();
		state.defs.assign(nu + 1, SH::ShieldDef{});
		state.hasDef.assign(nu + 1, false);
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud == nullptr) continue;
			const Params& cp = ud->customParams;
			const std::string* armour = Param(cp, "cmb_armour_class");
			if (armour == nullptr) armour = Param(cp, "armour_profile");
			const std::string arm = armour != nullptr ? *armour : std::string("unassigned");
			world.armourDef.emplace(arm, id);
			const std::string* kind = Param(cp, "shd_kind");
			if (kind == nullptr) continue;
			SH::ShieldDef& d = state.defs[id];
			d.kind = SH::KindOf(*kind);
			d.max = NumberOr(cp, "shd_max_health", 0);
			d.radius = NumberOr(cp, "shd_radius", 0) * config.elmosPerMu;
			d.height = NumberOr(cp, "shd_center_height", 0) * config.elmosPerMu;
			d.decay = NumberOr(cp, "shd_decay_time", -1);
			d.regen = NumberOr(cp, "shd_regen_rate", 0);
			d.regenDelay = NumberOr(cp, "shd_regen_delay", 0);
			d.recharge = NumberOr(cp, "shd_recharge_time", -1);
			d.drainRecharge = NumberOr(cp, "shd_drain_recharge_time", 0);
			d.upkeep = NumberOr(cp, "shd_upkeep_energy", 0);
			d.spill = NumberOr(cp, "shd_spill", -1);
			const std::string* absorb = Param(cp, "shd_absorb");
			if (absorb != nullptr) d.absorb = ParseAbsorb(*absorb);
			d.armour = arm;
			state.hasDef[id] = true;
		}
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		weapons.assign(nw + 1, WeaponInfo{});
		for (int id = 0; id <= nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd == nullptr) continue;
			WeaponInfo& w = weapons[id];
			w.known = true;
			w.damage = wd->damages.Get(0);
			const std::string* dt = Param(wd->customParams, "damage_type");
			if (dt != nullptr) w.dtype = *dt;
			const float aoe = wd->damages.damageAreaOfEffect;
			w.area = aoe > 1;
			w.radius = aoe / 2;   // KT1 lint: allow number-label the Lua's aoe / 2: the radius is half the area of effect
			const std::string* art = Param(wd->customParams, "artillery");
			w.artillery = art != nullptr && *art == "1";
			w.beam = wd->type == "BeamLaser";
		}
	}

	const WeaponInfo* Weapon(int32_t id) const {
		return (id >= 0 && static_cast<size_t>(id) < weapons.size() && weapons[id].known) ? &weapons[id] : nullptr;
	}

	static bool Stopper(const SH::ShieldDef& d) { return d.radius > 0 && (d.kind == SH::Kind::Bubble || d.kind == SH::Kind::AntiArtillery); }
	bool Enemy(int32_t ally, int32_t unit) { return ally != NONE && ally != world.AllyTeam(unit); }
	static float Dist3(float ax, float ay, float az, const float (&c)[3]) {
		return std::sqrt((ax - c[0]) * (ax - c[0]) + (ay - c[1]) * (ay - c[1]) + (az - c[2]) * (az - c[2]));
	}

	void RegisterPhases() {
		Phases::Add(NAME, Phase::FrameStart, 0, MaskOf(EventType::UnitCreated), [this](const SimContext& c) { Step(c); });
	}

	void RegisterHooks() {
		SimHooks::AddProjectileCreated(NAME, HOOK_ORDER, [this](const CProjectile* p) { Created(p); });
		SimHooks::AddProjectileDestroyed(NAME, HOOK_ORDER, [this](const CProjectile* p) { Destroyed(p); });
		SimHooks::AddExplosion(NAME, HOOK_ORDER, [this](int wdID, const WeaponDef*, const CExplosionParams& p) { return Exploded(wdID, p); });
		SimHooks::AddUnitDestroyed(NAME, HOOK_ORDER, [this](const CUnit* u, const CUnit*, int) { state.UnitDestroyed(u->id); });
		AllowChain::AddPreDamage(NAME, HOOK_ORDER, [this](const PreDamage& d, float& damage, float& impulseMult, Faked) {
			PreDamaged(d, damage, impulseMult);
		});
	}

	// gadget:ProjectileCreated
	void Created(const CProjectile* pro) {
		if (state.shields.empty() || !pro->weapon) return;
		const CWeaponProjectile* wp = static_cast<const CWeaponProjectile*>(pro);
		if (wp->GetWeaponDef() == nullptr) return;
		Flight f;
		f.weapon = wp->GetWeaponDef()->id;
		f.attacker = static_cast<int32_t>(pro->GetOwnerID());   // as given (-1: none); the ally only of a valid unit
		const CUnit* owner = f.attacker >= 0 ? unitHandler.GetUnit(f.attacker) : nullptr;
		f.ally = owner != nullptr ? owner->allyteam : NONE;
		f.lx = pro->pos.x; f.ly = pro->pos.y; f.lz = pro->pos.z;
		for (const SH::Shield& s : state.shields) {   // C-PRJ-6: ascending unit id
			const SH::ShieldDef& d = state.defs[s.def];
			if (d.radius <= 0) continue;
			float c[3];
			const bool in = SH::Centre(state, s, world, c) && Dist3(f.lx, f.ly, f.lz, c) < d.radius;
			f.inside.emplace_back(s.unit, in);
		}
		flying[pro->id] = std::move(f);
	}

	// the blast of area projectile pro (made on the first unit it hits, or where it ended)
	StoredBlast* ProjectileBlast(int32_t pro, const CProjectile* p, int32_t frame) {
		const BlastKey key{BlastKey::Projectile, pro, 0, 0};
		const auto found = blasts.find(key);
		if (found != blasts.end()) return &found->second;
		const auto fl = flying.find(pro);
		if (fl == flying.end()) return nullptr;
		const WeaponInfo* w = Weapon(fl->second.weapon);
		if (w == nullptr || !w->area) return nullptr;
		if (p == nullptr) p = projectileHandler.GetProjectileBySyncedID(pro);
		const float x = p != nullptr ? p->pos.x : fl->second.lx;
		const float y = p != nullptr ? p->pos.y : fl->second.ly;
		const float z = p != nullptr ? p->pos.z : fl->second.lz;
		return NewBlast(key, x, y, z, w->radius, w->damage, w->dtype, fl->second.ally, fl->second.attacker, frame);
	}

	StoredBlast* NewBlast(const BlastKey& key, float x, float y, float z, float r, float amount, const std::string& dtype,
		int32_t ally, int32_t attacker, int32_t frame) {
		StoredBlast& sb = blasts[key];
		sb = StoredBlast{};
		sb.frame = frame;
		SH::Blast& b = sb.blast;
		b.x = x; b.y = y; b.z = z; b.r = r; b.amount = amount; b.dtype = dtype; b.ally = ally; b.attacker = attacker; b.step = frame;
		SH::BlastAbsorb(state, b, frame, world);
		return &sb;
	}

	// gadget:ProjectileDestroyed
	void Destroyed(const CProjectile* pro) {
		const auto it = flying.find(pro->id);
		if (it == flying.end()) return;
		if (!it->second.stopped) ProjectileBlast(pro->id, pro, gs->frameNum);   // a burst that hit no unit
		flying.erase(pro->id);
	}

	// gadget:Explosion: the blast at the explosion's own centre, found again by projectile or by weapon and attacker
	bool Exploded(int wdID, const CExplosionParams& p) {
		const WeaponInfo* w = Weapon(wdID);
		if (w == nullptr || !w->area || state.shields.empty()) return false;
		const int32_t f = gs->frameNum;
		const int32_t pro = (p.projectileID == static_cast<uint32_t>(-1)) ? NONE : static_cast<int32_t>(p.projectileID);
		const int32_t owner = p.owner != nullptr ? p.owner->id : NONE;
		const auto fl = pro != NONE ? flying.find(pro) : flying.end();
		StoredBlast* b = nullptr;
		if (pro != NONE) {
			const auto it = blasts.find(BlastKey{BlastKey::Projectile, pro, 0, 0});
			if (it != blasts.end()) b = &it->second;
		}
		if (b == nullptr || b->frame != f) {   // (a projectile id used again)
			const int32_t ally = fl != flying.end() ? fl->second.ally : (p.owner != nullptr ? p.owner->allyteam : NONE);
			const int32_t attacker = fl != flying.end() ? fl->second.attacker : owner;
			const BlastKey key = pro >= 0 ? BlastKey{BlastKey::Projectile, pro, 0, 0} : BlastKey{BlastKey::Exploded, wdID, owner, f};
			b = NewBlast(key, p.pos.x, p.pos.y, p.pos.z, w->radius, w->damage, w->dtype, ally, attacker, f);
		}
		byShooter[{wdID, owner}] = *b;
		return false;
	}

	// gadget:UnitPreDamaged (CMB-010 v6 R8, CMB-009 v3 R9, CMB-012 R1, CMB-011)
	void PreDamaged(const PreDamage& d, float& damage, float& impulseMult) {
		if (damage <= 0) return;
		const int32_t f = gs->frameNum;
		const int32_t u = d.unit->id;
		const WeaponInfo* w = Weapon(d.weaponDefID);
		if (w != nullptr && w->area && !state.shields.empty()) {
			const SH::Blast* b = nullptr;
			if (d.projectileID >= 0) {
				const auto it = blasts.find(BlastKey{BlastKey::Projectile, d.projectileID, 0, 0});
				if (it != blasts.end() && it->second.frame >= f - keepSteps) b = &it->second.blast;
			}
			if (b == nullptr) {
				const auto it = byShooter.find({d.weaponDefID, d.attacker != nullptr ? d.attacker->id : NONE});
				if (it != byShooter.end() && it->second.frame >= f - keepSteps) b = &it->second.blast;
			}
			if (b == nullptr && d.projectileID >= 0 && flying.count(d.projectileID) != 0) {
				const StoredBlast* sb = ProjectileBlast(d.projectileID, nullptr, f);
				if (sb != nullptr) b = &sb->blast;
			}
			if (b != nullptr) damage = (b->amount <= 0) ? damage : SH::Shelter(state, *b, u, damage, world);
			if (damage <= 0) { damage = 0; impulseMult = 0; return; }
		}
		// R9: a beam that meets an up enemy bubble stops at its surface, unless the shooter stands inside it
		if (w != nullptr && w->beam && d.attacker != nullptr) {
			const float3& a = d.attacker->pos;
			const float3& t = d.unit->midPos;
			const int32_t aAlly = d.attacker->allyteam;
			for (const SH::Shield& s : state.shields) {
				if (!s.up || state.defs[s.def].kind != SH::Kind::Bubble || world.AllyTeam(s.unit) == aAlly) continue;
				if (SH::Inside(state, s.unit, t.x, t.y, t.z, world) && !SH::Inside(state, s.unit, a.x, a.y, a.z, world)) {
					SH::Hit(state, s.unit, w->damage, w->dtype, true, d.attacker->id, f, world);
					damage = 0; impulseMult = 0;
					return;
				}
			}
		}
		// CMB-012 R1: an up transport shield on the unit or its carrier
		const CUnit* carrier = d.unit->GetTransporter();
		for (const CUnit* v : {d.unit, carrier}) {
			const SH::Shield* s = v != nullptr ? state.Find(v->id) : nullptr;
			if (s != nullptr && s->up && state.defs[s->def].kind == SH::Kind::Transport) { damage = 0; impulseMult = 0; return; }
		}
		SH::Shield* s = state.Find(u);
		if (s != nullptr && s->up && state.defs[s->def].kind == SH::Kind::Personal) {
			damage = SH::PersonalHit(state, *s, damage, f);
			impulseMult = 0;
		}
	}

	void Step(const SimContext& c) {
		const int32_t f = c.frame;
		for (auto it = blasts.begin(); it != blasts.end();) it = (it->second.frame < f - keepSteps) ? blasts.erase(it) : std::next(it);
		for (auto it = byShooter.begin(); it != byShooter.end();) it = (it->second.frame < f - keepSteps) ? byShooter.erase(it) : std::next(it);
		c.events.ForEachRaised([this](const Event& e) {
			const CUnit* u = unitHandler.GetUnit(e.id);
			if (u != nullptr && !u->isDead && state.Find(e.id) == nullptr) state.UnitCreated(e.id, e.def);
		});
		Crossing(c);
		for (SH::Shield& s : state.shields) StepOne(c, s);
	}

	// projectiles crossing into bubbles (one sphere each, 3D), ascending projectile id
	void Crossing(const SimContext& c) {
		const int32_t f = c.frame;
		std::vector<int32_t> ids;
		ids.reserve(flying.size());
		for (const auto& kv : flying) ids.push_back(kv.first);
		for (const int32_t pro : ids) {
			const auto fl = flying.find(pro);
			if (fl == flying.end()) continue;
			CProjectile* p = projectileHandler.GetProjectileBySyncedID(pro);
			if (p == nullptr) continue;
			Flight& fp = fl->second;
			fp.lx = p->pos.x; fp.ly = p->pos.y; fp.lz = p->pos.z;
			const WeaponInfo* w = Weapon(fp.weapon);
			if (w == nullptr) continue;
			for (size_t k = 0; k < state.shields.size(); ++k) {
				SH::Shield& s = state.shields[k];
				const SH::ShieldDef& d = state.defs[s.def];
				if (!Stopper(d)) continue;
				float ctr[3];
				const bool inNow = SH::Centre(state, s, world, ctr) && Dist3(fp.lx, fp.ly, fp.lz, ctr) < d.radius;
				const bool stops = (d.kind == SH::Kind::AntiArtillery && w->artillery) || (d.kind == SH::Kind::Bubble && !w->area);
				if (inNow && !fp.Inside(s.unit) && s.up && Enemy(fp.ally, s.unit) && stops) {
					SH::Absorb(state, s, w->damage, w->dtype, f, true, fp.attacker, world);    // R2, R3 (CMB-012 R2)
					if (d.kind == SH::Kind::Bubble) SH::Spill(state, s, w->damage, w->dtype, f, fp.attacker, world);   // R5
					fp.stopped = true;
					c.Write([p] { p->Delete(); });
					flying.erase(pro);
					break;
				}
				fp.SetInside(s.unit, inNow || fp.Inside(s.unit));
			}
		}
	}

	bool ReturnLevel(int team) const {
		const CTeam* t = teamHandler.Team(team);
		if (t == nullptr) return true;
		const float cur = t->res.energy, cap = t->resStorage.energy;
		if (cap >= config.energyReturnLargeStore) return cur >= config.energyReturnAmount;
		return cur >= config.energyReturnRatio * cap;
	}

	// state, upkeep, regeneration (CMB-009), then the rules params the HUD reads
	void StepOne(const SimContext& c, SH::Shield& s) {
		CUnit* u = unitHandler.GetUnit(s.unit);
		if (u == nullptr) return;
		const SH::ShieldDef& d = state.defs[s.def];
		SH::StepInputs in;
		in.active = u->activated;
		in.carried = u->GetTransporter() != nullptr;
		in.upkeepRequested = d.upkeep > 0;
		if (in.active && !in.carried && in.upkeepRequested) {
			Economy::Request(c, u->team, {0.0f, d.upkeep / static_cast<float>(state.stepsPerSecond)}, consumer, s.unit, 0);   // R2, R2b
			in.powerFraction = Economy::PowerFraction(c, u->team);
		}
		if (SH::NeedsReturnLevel(s, in)) in.returnLevel = ReturnLevel(u->team);
		SH::StepShield(state, s, c.frame, in);
		if (c.check) {
			Check::Native(NAME, "health", s.unit, 0, 0, s.health);
			Check::Native(NAME, "up", s.unit, 0, 0, s.up ? 1.0f : 0.0f);
			return;
		}
		const int flick = s.decaying != NONE ? 1 : 0;
		c.Write([&] {
			SetParam(*u, "shield_health", s.health);   // hud_bars, hud_strip, hud_unitpanel
			SetParam(*u, "shield_up", s.up ? 1.0f : 0.0f);
			if (s.sentFlick != flick) { s.sentFlick = flick; SetParam(*u, "shield_flicker", static_cast<float>(flick)); }
		});
	}

	static void SetParam(CSolidObject& object, const char* name, float value) {
		LuaRulesParams::Param& p = object.modParams[name];   // as Spring.SetUnitRulesParam writes them, { inlos = true }
		p.los = LuaRulesParams::RULESPARAMLOS_INLOS;
		p.value.emplace<float>(value);
	}

	// the running rule for a synced caller, else nullptr
	static ShieldsRule* Self(lua_State* L) {
		ShieldsRule* r = live;
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LHit(lua_State* L) {
		ShieldsRule* r = Self(L);
		const float amount = luaL_checkfloat(L, 2);
		if (r == nullptr) { lua_pushnumber(L, amount); return 1; }
		const Check::Running run(NAME, r->SwitchMode() == Mode::Check);
		const std::string dtype = luaL_optstring(L, 3, "ordinary");
		const bool direct = lua_toboolean(L, 4) != 0;
		const int32_t attacker = lua_isnumber(L, 5) ? lua_toint(L, 5) : NONE;
		lua_pushnumber(L, SH::Hit(r->state, luaL_checkint(L, 1), amount, dtype, direct, attacker, gs->frameNum, r->world));
		return 1;
	}

	static int LBlast(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r == nullptr) return 0;
		const Check::Running run(NAME, r->SwitchMode() == Mode::Check);
		const int32_t f = gs->frameNum;
		const int32_t seq = ++r->blastSeq;
		const int32_t ally = lua_isnumber(L, 7) ? lua_toint(L, 7) : NONE;
		const int32_t attacker = lua_isnumber(L, 8) ? lua_toint(L, 8) : NONE;
		r->NewBlast(BlastKey{BlastKey::Called, seq, 0, 0}, luaL_checkfloat(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3),
			luaL_checkfloat(L, 4), luaL_checkfloat(L, 5), luaL_optstring(L, 6, "ordinary"), ally, attacker, f);
		lua_pushnumber(L, seq);
		return 1;
	}

	static int LShelter(lua_State* L) {
		ShieldsRule* r = Self(L);
		const float damage = luaL_checkfloat(L, 3);
		if (r == nullptr || !lua_isnumber(L, 1)) { lua_pushnumber(L, damage); return 1; }
		const auto it = r->blasts.find(BlastKey{BlastKey::Called, lua_toint(L, 1), 0, 0});
		if (it == r->blasts.end() || it->second.blast.amount <= 0) { lua_pushnumber(L, damage); return 1; }
		lua_pushnumber(L, SH::Shelter(r->state, it->second.blast, luaL_checkint(L, 2), damage, r->world));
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
		if (r == nullptr || !lua_isnumber(L, 2)) { lua_pushnumber(L, 0); return 1; }
		const Check::Running run(NAME, r->SwitchMode() == Mode::Check);
		lua_pushnumber(L, SH::TopUp(r->state, luaL_checkint(L, 1), lua_tofloat(L, 2)));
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

	static int LGet(lua_State* L) {
		ShieldsRule* r = Self(L);
		const SH::Shield* s = r != nullptr ? r->state.Find(luaL_checkint(L, 1)) : nullptr;
		if (s == nullptr) return 0;
		lua_pushnumber(L, s->health);
		lua_pushboolean(L, s->up);
		lua_pushnumber(L, r->state.defs[s->def].max);
		return 3;
	}

	static int LSetDecayTime(lua_State* L) {
		ShieldsRule* r = Self(L);
		if (r != nullptr) r->state.values.decayOverride = lua_isnumber(L, 1) ? lua_tofloat(L, 1) : -1.0f;
		return 0;
	}

	static inline ShieldsRule* live = nullptr;

	ShieldsConfig config;
	SH::ShieldState state;
	EngineWorld world;
	std::vector<WeaponInfo> weapons;
	std::map<int32_t, Flight> flying;                        // ascending projectile id
	std::map<BlastKey, StoredBlast> blasts;
	std::map<std::pair<int32_t, int32_t>, StoredBlast> byShooter;   // (weapon def, attacker or -1): this frame's blast
	int32_t blastSeq = 0;
	int32_t keepSteps = 0;
	Economy::ConsumerId consumer = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Shields, 4700, ShieldsRule)

} // namespace KT1
