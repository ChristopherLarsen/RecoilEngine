/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Defence (version 1). Missile and torpedo defence (REQ CMB-015 v1, CMB-025 v1): a defence weapon shoots the nearest
// enemy missile of its kind in range that has a place free for one more shooter, one per fire period. Ported from cmb_defence.lua as the Lua has it (LUA-FREE S22).
//
// Replaces:   the rules of LuaRules/Gadgets/cmb_defence.lua, which hands its call-ins over (same call-in, same layer 0)
//             and keeps GG.CmbDefence as a bridge
// Switch:     mod option kt1_defence = 0 / 1; on by the archive marker; family combat. No check mode: it feeds back into what it reads
// Config:     gamedata/kt1/defence.lua
// Unit data:  customParams eco_code (the fire period by code); per weapon targetable, fx_design_class, fx_plain_class / fx_class,
//             below_water_only, prj_health, targets, interceptor, fire_period, flare_lure / flare_radius / flare_damage,
//             depthcharge_lure / depthcharge_radius / depthcharge_deflect; range_min (map units: no missile nearer);
//             a torpedo defence's charge: depthcharge_speed_max, depthcharge_water_speed, depthcharge_sink (elmos/s),
//             depthcharge_accel (elmos/s2, below 0 falls), depthcharge_accel_delay (s);
//             a homing one once its target is gone: defence_lost_accel (elmos/s2 along its path, below 0 slows),
//             defence_lost_fall (elmos/s2: it falls and lives out its flight time instead of 0.5 s);
//             a missile defence's shot: defence_flight = straight | homing | flare | redirect (none: it hits at once),
//             defence_speed_max (elmos/s), defence_accel (elmos/s2 along its path, below 0 slows), defence_fall (elmos/s2, a flare's)
// Phases:     none: the gadget's call-ins drive it
// State:      Core/Defence/DefenceState.h: missiles, defenders, flares, charges, interceptors in flight, the periods shared with the silo missile defence
// Saved game: Persist::Saved, Core/Defence/DefenceSave.h
// Writes:     the deletion of a missile that is shot down or flare-killed; a lured missile's new target and lifetime;
//             a defence's interceptors: their launch, velocity each step, lifetime and impact;
//             a redirected missile: the old one's deletion, the new one's launch and its turn back
// Lua (synced handles only), called by cmb_defence.lua and spc_silo.lua:
//   ProjectileCreated(pro, owner, wd), ProjectileDestroyed(pro), UnitCreated(u, def), UnitDestroyed(u)
//   Adopt(u, def): a unit made before the gadget (one it has is left alone)
//   GameFrame(f) -> whether it shot; Take() -> the shots and kills since, as GG.CmbDefence's entries ({ kill = true, ... })
//   Watched() -> the missile, flare and charge weapon defs; ShareOn(), AbmReady(u) -> step | nothing, SetAbmReady(u, step | nil): spc_silo's table
// Determinism: defenders ascending unit id, guns ascending weapon number, missiles ascending projectile id (a tie in distance
//             takes the lowest id, the Lua's rule too since S22).
// Doc:        game-build docs/engine/rules/defence.md

#include "Game/KT1/Core/Defence/HoldFire.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Defence/DefenceSave.h"
#include "Game/KT1/Core/Defence/MissileClass.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Defence/TorpedoDefence.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Projectiles/ProjectilesApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/MathConstants.h"
#include "System/ObjectDependenceTypes.h"
#include "System/TimeProfiler.h"
#include "streflop_cond.h"   // math:: trig, the same on every machine

namespace KT1 {
namespace {

namespace DF = Core::Defence;
using Data::Param;
using Data::ParamIs;
using Data::ParamNumber;
using Rules::Defence::DefendsTorpedo;
using Rules::Defence::LaunchesInterceptor;
using Rules::Defence::RocketFlight;
using Rules::Defence::RocketFlightOf;

constexpr const char* NAME = "Defence";
constexpr int32_t NONE = DF::NONE;
constexpr float ROUND = 0.5f;   // DESIGN: the Lua's floor(x + 0.5)
constexpr float LURE_TURN = 120;          // PARITY:projectiles flare lure: degrees a second
constexpr float REDIRECT_TURN = 240;      // PARITY:projectiles missile redirect: degrees a second while it climbs
constexpr float RETURN_TURN = 80;         // PARITY: ... and once it goes for its launcher
constexpr float REDIRECT_LIFE_S = 30;     // PARITY: ... and its lifetime from the redirect
constexpr float REDIRECT_CLIMB = 12;      // PARITY: ... it heads for a point this far up, map units
constexpr float REDIRECT_ASIDE = 2;       // PARITY: ... and up to this far aside, map units
constexpr float LIFE_OF_RANGE = 1.5f;     // DESIGN: a missile interceptor with no flight time of its own lives 1.5 times its range

struct MissileDef { bool known = false; float health = 0; DF::MissileKind kind = DF::MissileKind::Rocket; };
struct Entry { bool kill = false; int32_t unit = NONE, step = 0, target = NONE; bool at = false; float x = 0, z = 0; };

int32_t Period(float seconds) {   // as a gun's fire period: half up at 30 steps a second, else a half to the even one (SIM-10HZ C1)
	const int sps = Core::Rate::StepsPerSecond();
	return Core::UnitScript::PeriodFrames(seconds * static_cast<float>(sps), true, sps);
}

float TurnPerStep(float degreesPerSecond) { return degreesPerSecond * math::DEG_TO_RAD / static_cast<float>(Core::Rate::StepsPerSecond()); }

// the death dependence a weapon projectile's constructor registers for a target of this kind (DamageWorld::DepType):
// without it DependentDied never nulls the target when the target dies
DependenceType TargetDependence(const CWorldObject* o) {
	if (dynamic_cast<const CSolidObject*>(o) != nullptr) return DEPENDENCE_WEAPONTARGET;
	if (dynamic_cast<const CWeaponProjectile*>(o) != nullptr) return DEPENDENCE_INTERCEPTTARGET;
	return DEPENDENCE_NONE;
}

// how a weapon def's projectile is classified (ReadWeapon and, before Start fills the tables, LuaPasses read it alike)
using Look = DF::MissileClass;
Look Classify(const WeaponDef& wd) {
	const auto& cp = wd.customParams;
	const std::string* own = Param(cp, "fx_design_class");   // DS-000131
	const std::string* look = Param(cp, "fx_plain_class");
	if (look == nullptr) look = Param(cp, "fx_class");
	DF::MissileClassInput in;
	if (own != nullptr) in.designClass = *own;
	if (look != nullptr) in.plainClass = *look;
	in.targetable = ParamIs(cp, "targetable", "1");
	in.belowWaterOnly = ParamIs(cp, "below_water_only", "1");
	in.notTactical = ParamIs(cp, "not_tactical", "1");
	return DF::ClassifyMissile(in);
}

// what a def's projectiles are to the defence. An interceptor may look like a missile: it never is one
Look MissileLook(const WeaponDef& wd) { return DefendsTorpedo(wd) || RocketFlightOf(wd) != RocketFlight::None ? Look{} : Classify(wd); }

CWeaponProjectile* WeaponShot(int32_t projectile) {
	CProjectile* p = projectileHandler.GetProjectileBySyncedID(projectile);
	return p != nullptr && p->weapon ? static_cast<CWeaponProjectile*>(p) : nullptr;
}

// DamageWorld::SetAim: the old target's dependence goes first
void Aim(CWeaponProjectile& w, CWorldObject* at) {
	if (CWorldObject* old = w.GetTargetObject()) {
		w.DeleteDeathDependence(old, TargetDependence(old));
		w.SetTargetObject(nullptr);
	}
	if (at == nullptr) return;
	w.AddDeathDependence(at, TargetDependence(at));
	w.SetTargetObject(at);
}

class EngineWorld final : public DF::DefenceWorld {
public:
	const std::vector<DF::DefenceWeapon>* weapons = nullptr;   // the state's table, by weapon def id
	std::vector<int32_t> periods;   // by unit def id, steps
	std::vector<Entry> entries;     // not match state: taken after each step

	bool UnitPosition(int32_t unit, float (&p)[3]) override {
		const CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr) return false;
		p[0] = u->pos.x; p[1] = u->pos.y; p[2] = u->pos.z;
		return true;
	}
	bool OnLand(int32_t unit) override {
		const CUnit* u = unit >= 0 ? unitHandler.GetUnit(unit) : nullptr;
		return u != nullptr && std::string_view(SupComLayer::Name(*u)) == "land";
	}
	bool Elsewhere(int32_t unit) override { return SiloApi::Aims(unit); }
	bool SameSide(int32_t a, int32_t b) override { return Sides::Same(a, b); }
	int32_t AllyTeam(int32_t unit) override {
		const CUnit* u = unit >= 0 ? unitHandler.GetUnit(unit) : nullptr;
		return u != nullptr ? u->allyteam : NONE;
	}
	bool Inactive(int32_t unit) override {
		const CUnit* u = unitHandler.GetUnit(unit);
		return u == nullptr || !u->CanUpdateWeapons() || !Core::Defence::AutoIntercepts(u->fireState);   // DS-000024
	}
	bool MissilePosition(int32_t projectile, float (&p)[3]) override {
		const CProjectile* m = projectileHandler.GetProjectileBySyncedID(projectile);
		if (m == nullptr) return false;
		p[0] = m->pos.x; p[1] = m->pos.y; p[2] = m->pos.z;
		return true;
	}
	int32_t PeriodOverride(int32_t unit) override {
		const CUnit* u = unitHandler.GetUnit(unit);
		return u != nullptr ? periods[u->unitDef->id] : NONE;
	}
	void Shot(int32_t unit, int32_t step, int32_t missile) override { entries.push_back({false, unit, step, missile, false, 0, 0}); }
	// The engine's own weapon never fires here, so neither its flash nor its beam would show. No damage: the state's hit does that.
	void Fired(int32_t unit, int32_t weapon, int32_t weaponDef, int32_t shots, int32_t missile) override {
		CUnit* u = unitHandler.GetUnit(unit);
		const CProjectile* m = projectileHandler.GetProjectileBySyncedID(missile);
		const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(weaponDef);
		CKT1UnitScript* us = u != nullptr ? dynamic_cast<CKT1UnitScript*>(u->script) : nullptr;
		if (us == nullptr || m == nullptr || wd == nullptr) return;
		const int num = weapon - 1;   // the engine counts weapons from 0
		// a turret does not follow missiles: a missile defence's flash points at its target; a torpedo defence's leaves along the muzzle
		const bool atTarget = (*weapons)[static_cast<size_t>(weaponDef)].kind == DF::MissileKind::Rocket;
		for (int32_t k = 0; k < shots; ++k) {
			const float3 from = us->DefenceFlash(num, k, atTarget ? &m->pos : nullptr);
			if (wd->type != "BeamLaser") continue;   // a big beam (largeBeamLaser) has a projectile type of its own
			constexpr float FULL = 255;   // BeamLaser.cpp: a colour's brightness, over the weapon's intensity
			ProjectileParams params;
			params.weaponDef = wd;
			params.weaponNum = num;
			params.owner = u;
			params.ownerID = u->id;
			params.teamID = u->team;
			params.pos = from;
			params.end = m->pos;
			params.ttl = std::max(1, wd->beamLaserTTL);
			params.startAlpha = params.endAlpha = std::min(wd->intensity * FULL, FULL);
			WeaponProjectileFactory::LoadProjectile(params);   // KT1 lint: allow direct-write FrameStart, as Launch
		}
	}
	void Lure(int32_t missile, int32_t flare) override {
		CWeaponProjectile* w = WeaponShot(missile);
		CProjectile* f = projectileHandler.GetProjectileBySyncedID(flare);
		if (w == nullptr || f == nullptr) return;
		Aim(*w, f);
		w->SetTimeToLive(Period(3.05f));   // DESIGN: near the original 3 s
		ProjectilesApi::SetTurn(missile, TurnPerStep(LURE_TURN));   // a missile with a flight steers by that: LureAim gives it the flare
		ProjectilesApi::SetWeave(missile, 0, 0);
	}
	// from the k-th muzzle of the firing: a torpedo's along it, a missile's at where the two meet (its turret does not follow missiles)
	int32_t Launch(int32_t unit, int32_t weapon, int32_t weaponDef, int32_t shot, int32_t missile) override {
		const CProjectile* m = projectileHandler.GetProjectileBySyncedID(missile);
		return m != nullptr ? LaunchAt(unit, weapon, weaponDef, shot, m->pos, m->speed) : NONE;
	}
	int32_t LaunchAt(int32_t unit, int32_t weapon, int32_t weaponDef, int32_t shot, const float3& target, const float3& targetSpeed) {
		CUnit* u = unitHandler.GetUnit(unit);
		ProjectileParams params;
		params.weaponDef = weaponDefHandler->GetWeaponDefByID(weaponDef);
		if (u == nullptr || u->script == nullptr || params.weaponDef == nullptr) return NONE;
		const int num = weapon - 1;   // the engine counts weapons from 0
		const CKT1UnitScript* us = dynamic_cast<const CKT1UnitScript*>(u->script);
		const int piece = us != nullptr ? us->MuzzlePiece(num, shot) : u->script->QueryWeapon(num);
		float3 pos = u->relMidPos, dir = FwdVector;
		u->script->GetEmitDirPos(piece, pos, dir);
		const DF::DefenceWeapon& w = (*weapons)[static_cast<size_t>(weaponDef)];
		float speed = params.weaponDef->startvelocity > 0 ? params.weaponDef->startvelocity : params.weaponDef->projectilespeed;
		const float cap = w.tracks ? w.speed : w.maxSpeed;   // PARITY:engine: its first move is held to its speed cap already
		if (cap > 0) speed = std::min(speed, cap);
		params.pos = u->GetObjectSpacePos(pos);
		params.speed = u->GetObjectSpaceVec(dir).SafeNormalize() * speed;
		params.end = target;
		params.owner = u;
		params.ownerID = u->id;
		params.teamID = u->team;
		params.weaponNum = num;
		params.ttl = params.weaponDef->flighttime;
		if (w.kind == DF::MissileKind::Rocket) {
			const float from[3] = {params.pos.x, params.pos.y, params.pos.z}, at[3] = {target.x, target.y, target.z};
			const float still[3] = {0, 0, 0}, moves[3] = {targetSpeed.x, targetSpeed.y, targetSpeed.z};
			const float top = w.tracks ? std::max(speed, w.speed) : speed;
			float meet[3];
			if (w.flare) DF::MeetPoint(from, speed, at, still, meet);   // DESIGN: a flare only has to come near
			else DF::MeetPoint(from, top, at, moves, meet);
			params.end = float3(meet[0], meet[1], meet[2]);
			params.speed = (params.end - params.pos).SafeNormalize() * speed;
			if (params.ttl <= 0 && speed > 0) params.ttl = static_cast<int>(std::ceil(LIFE_OF_RANGE * w.range / speed));
		}
		const unsigned int id = WeaponProjectileFactory::LoadProjectile(params);   // KT1 lint: allow direct-write FrameStart, as the Lua
		return id == static_cast<unsigned int>(-1) ? NONE : static_cast<int32_t>(id);
	}
	bool Motion(int32_t projectile, float (&p)[3], float (&v)[3]) override {
		const CWeaponProjectile* s = WeaponShot(projectile);
		if (s == nullptr || s->deleteMe || !s->checkCol) return false;   // a spent laser fades for a while: it hits nothing
		p[0] = s->pos.x; p[1] = s->pos.y; p[2] = s->pos.z;
		v[0] = s->speed.x; v[1] = s->speed.y; v[2] = s->speed.z;
		return true;
	}
	void SetVelocity(int32_t projectile, const float (&v)[3]) override {
		if (CWeaponProjectile* s = WeaponShot(projectile)) s->SetVelocityAndSpeed(float3(v[0], v[1], v[2]));
	}
	void StepVelocity(int32_t projectile, const float (&v)[3], float ceiling) override {
		if (CWeaponProjectile* s = WeaponShot(projectile)) s->StepVelocity(float3(v[0], v[1], v[2]), ceiling);
	}
	void SetLife(int32_t projectile, int32_t steps) override {
		if (CWeaponProjectile* s = WeaponShot(projectile)) s->SetTimeToLive(steps);
	}
	void Burst(int32_t projectile, int32_t missile) override {
		if (CWeaponProjectile* s = WeaponShot(projectile)) s->CollideWithShot(WeaponShot(missile));
	}
	void LureTorpedo(int32_t missile, int32_t charge) override {
		CWeaponProjectile* w = WeaponShot(missile);
		CWeaponProjectile* c = WeaponShot(charge);
		if (w != nullptr && c != nullptr) Aim(*w, c);
	}
	// a torpedo with a flight steers by the flight, not by the engine's target
	void LureAim(int32_t missile, const float (&p)[3]) override { ProjectilesApi::SetAimAt(missile, p); }
	void LureLost(int32_t missile) override {
		CWeaponProjectile* s = WeaponShot(missile);
		if (s == nullptr) return;
		CUnit* at = nullptr;   // what its own weapon aims at now
		const CUnit* owner = unitHandler.GetUnit(s->GetOwnerID());
		if (owner != nullptr && !owner->isDead) {
			for (const CWeapon* w : owner->weapons) {
				if (w->weaponDef != s->GetWeaponDef()) continue;
				const SWeaponTarget& t = w->GetCurrentTarget();
				if (t.type == Target_Unit && t.unit != nullptr && !t.unit->isDead) { at = t.unit; break; }
			}
		}
		Aim(*s, at);
		if (at != nullptr) ProjectilesApi::SetAim(missile, at->id);
		else s->SetTimeToLive(Period(DF::LOST_LIFE_S));
	}
	int32_t Redirect(int32_t unit, int32_t missile, int32_t& launcher) override {
		CUnit* u = unitHandler.GetUnit(unit);
		CWeaponProjectile* s = WeaponShot(missile);
		if (u == nullptr || s == nullptr || s->deleteMe) return NONE;
		const CUnit* owner = unitHandler.GetUnit(s->GetOwnerID());
		const auto aside = [] { return (gsRNG.NextFloat() * 2 - 1) * REDIRECT_ASIDE * static_cast<float>(SQUARE_SIZE); };
		const float ax = aside(), az = aside();
		ProjectileParams params;
		params.weaponDef = s->GetWeaponDef();
		params.pos = s->pos;
		params.speed = s->speed;
		params.end = s->pos + float3(ax, REDIRECT_CLIMB * static_cast<float>(SQUARE_SIZE), az);
		params.owner = u;
		params.ownerID = u->id;
		params.teamID = u->team;
		params.ttl = Period(REDIRECT_LIFE_S);
		params.upTime = 0;   // it has been launched already
		const unsigned int id = WeaponProjectileFactory::LoadProjectile(params);   // KT1 lint: allow direct-write FrameStart, as Launch
		if (id == static_cast<unsigned int>(-1)) return NONE;
		const int32_t made = static_cast<int32_t>(id);
		if (CWeaponProjectile* n = WeaponShot(made)) {   // what its launch changed: a redirect keeps the old heading and speed
			n->SetVelocityAndSpeed(params.speed);
			n->SetTimeToLive(params.ttl);
			const float up[3] = {params.end.x, params.end.y, params.end.z};
			if (ProjectilesApi::SetAimAt(made, up)) ProjectilesApi::SetTurn(made, TurnPerStep(REDIRECT_TURN));
			else n->SetVelocityAndSpeed((params.end - params.pos).SafeNormalize() * params.speed.Length());   // DESIGN: one that cannot steer is turned at once
		}
		launcher = owner != nullptr && !owner->isDead ? owner->id : NONE;
		s->Delete();   // it does not split: it was not shot down
		return made;
	}
	void ReturnTo(int32_t missile, int32_t unit) override {
		CWeaponProjectile* s = WeaponShot(missile);
		CUnit* u = unitHandler.GetUnit(unit);
		if (s == nullptr || u == nullptr) return;
		Aim(*s, u);
		if (ProjectilesApi::SetAim(missile, unit)) ProjectilesApi::SetTurn(missile, TurnPerStep(RETURN_TURN));
		else s->SetVelocityAndSpeed((u->midPos - s->pos).SafeNormalize() * s->speed.Length());
	}
	float Random() override { return gsRNG.NextFloat(); }
	void Kill(int32_t unit, int32_t step, int32_t missile) override {
		Entry e{true, unit, step, missile, false, 0, 0};
		CProjectile* m = projectileHandler.GetProjectileBySyncedID(missile);
		if (m != nullptr) {
			e.at = true;
			e.x = m->pos.x;
			e.z = m->pos.z;
			Damage::ShotDown(missile, {m->pos.x, m->pos.y, m->pos.z});   // DS-000222: before it goes
			if (CWeaponProjectile* s = WeaponShot(missile)) {   // PARITY: its shot-down effect
				if (s->GetWeaponDef() != nullptr) Fx::ShotRemoved(s->GetWeaponDef()->id, s->pos);
				s->DeleteShotDown();
			}
			else m->Delete();
		}
		entries.push_back(e);
	}
};

class DefenceRule : public Rule {
public:
	DefenceRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_defence.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void LoadConfig(const LuaTable& cfg) override {
		SetRules(cfg.GetFloat("death_threshold", 0), cfg.GetFloat("scan_extra_steps", 0));
		const LuaTable list = cfg.SubTable("fire_period");
		for (int i = 1; i <= list.GetLength(); ++i) {
			const LuaTable p = list.SubTable(i);
			firePeriod[p.GetString("code", "")] = p.GetFloat("seconds", 0);
		}
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("death_threshold", values.threshold);
		v.Add("scan_extra_steps", static_cast<float>(values.extraSteps));
	}

	void Start() override {
		ReadDefs();
		values.stepsPerSecond = Core::Rate::StepsPerSecond();
	}
	void LuaPasses(std::vector<LuaPass>& out) const override {
		LuaPass p{"Missile defence", 0, {"GameFrame", "ProjectileCreated", "ProjectileDestroyed", "UnitCreated", "UnitDestroyed"}, {}, {}};
		// the passes are snapshotted at EnsureInit, before Start fills the tables: read the defs themselves
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		for (int id = 0; id < nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd == nullptr) continue;
			const Look look = MissileLook(*wd);
			if (look.rocket || look.torpedo || LaunchesInterceptor(*wd) || ParamIs(wd->customParams, "flare_lure", "1") || ParamIs(wd->customParams, "depthcharge_lure", "1")) p.shots.push_back(id);
		}
		out.push_back(std::move(p));
	}
	void RunPass(const std::string&, int frame) override {
		if (!taken) world.entries.clear();
		DF::Step(state, frame, values, world);
	}
	bool PassShot(const std::string&, bool made, int projectile, int owner, int weapon) override {
		if (made) ShotMade(projectile, true, owner, weapon);
		else ShotGone(projectile);
		return true;
	}
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		state.DefenderGone(gone.unit);
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		return PassDoors::Answer(L, first, callin, {{"ProjectileCreated", LProjectileCreated, {0, 1, 2}}, {"ProjectileDestroyed", LProjectileDestroyed, {0}},   // DESIGN: the call-ins' arguments
			{"UnitCreated", LUnitCreated, {0, 1}}, {"UnitDestroyed", LUnitDestroyed, {0}}});
	}

	uint32_t SaveVersion() const override { return DF::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { DF::SaveDefence(state, out); }
	uint32_t MinLoadVersion() const override { return DF::MIN_SAVE_VERSION; }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version >= DF::MIN_SAVE_VERSION && version <= DF::SAVE_VERSION && SwitchMode() == Mode::On && DF::LoadDefence(state, in, version);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "ProjectileCreated", LProjectileCreated);
		LuaPushRawNamedCFunc(L, "ProjectileDestroyed", LProjectileDestroyed);
		LuaPushRawNamedCFunc(L, "UnitCreated", LUnitCreated);
		LuaPushRawNamedCFunc(L, "Adopt", LAdopt);
		LuaPushRawNamedCFunc(L, "UnitDestroyed", LUnitDestroyed);
		LuaPushRawNamedCFunc(L, "GameFrame", LGameFrame);
		LuaPushRawNamedCFunc(L, "Take", LTake);
		LuaPushRawNamedCFunc(L, "Watched", LWatched);
		LuaPushRawNamedCFunc(L, "ShareOn", LShareOn);
		LuaPushRawNamedCFunc(L, "AbmReady", LAbmReady);
		LuaPushRawNamedCFunc(L, "SetAbmReady", LSetAbmReady);
		LuaPushRawNamedCFunc(L, "SetRules", LSetRules);
	}

private:
	void SetRules(float threshold, float extraSteps) {
		values.threshold = threshold;
		values.extraSteps = Core::Rate::Of30(static_cast<int32_t>(std::ceil(extraSteps)));   // the data counts frames of 30 a second. The gadget compares whole steps with it: the first at or after
	}

	void ReadDefs() {
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		missiles.assign(nw + 1, MissileDef{});
		state.weapons.assign(nw + 1, DF::DefenceWeapon{});
		state.defends.assign(nw + 1, false);
		state.flareWeapons.assign(nw + 1, DF::FlareWeapon{});
		state.isFlare.assign(nw + 1, false);
		state.chargeWeapons.assign(nw + 1, DF::ChargeWeapon{});
		state.isCharge.assign(nw + 1, false);
		world.weapons = &state.weapons;
		for (int id = 0; id < nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd != nullptr) ReadWeapon(id, *wd);
		}
		const int nu = unitDefHandler->NumUnitDefs();
		world.periods.assign(nu + 1, NONE);
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud == nullptr) continue;
			const std::string* code = Param(ud->customParams, "eco_code");
			const auto it = firePeriod.find(code != nullptr ? *code : std::string());
			if (it != firePeriod.end()) world.periods[id] = Period(it->second);
		}
	}

	void ReadWeapon(int id, const WeaponDef& wd) {
		const auto& cp = wd.customParams;
		const Look look = MissileLook(wd);
		if (look.rocket || look.torpedo)
			missiles[id] = {true, ParamNumber(cp, "prj_health", 0), look.torpedo ? DF::MissileKind::Torpedo : DF::MissileKind::Rocket};   // 07-026: absent prj_health = no health, dies on any hit
		if (ParamIs(cp, "flare_lure", "1")) {   // DESIGN: the Aeon flare projectile's lure (07-002); a flare need not defend
			state.isFlare[id] = true;
			DF::FlareWeapon& fw = state.flareWeapons[id];
			fw.radii[2] = ParamNumber(cp, "flare_radius", fw.radii[2]);   // the outer sphere; the inner radii are not checked
			fw.damage = ParamNumber(cp, "flare_damage", 205);
		}
		if (ParamIs(cp, "depthcharge_lure", "1")) {   // DESIGN: the smart-charge decoy (07-001); a charge need not defend
			state.isCharge[id] = true;
			DF::ChargeWeapon& cw = state.chargeWeapons[id];
			cw.radius = ParamNumber(cp, "depthcharge_radius", 9.5f);
			cw.deflect = static_cast<int32_t>(ParamNumber(cp, "depthcharge_deflect", 3));
		}
		const std::string* targets = Param(cp, "targets");
		const bool roster = targets != nullptr && targets->find("incoming rocket") != std::string::npos;
		const bool torp = targets != nullptr && targets->find("incoming torpedo") != std::string::npos;
		const bool interceptor = ParamIs(cp, "interceptor", "1");
		if (!interceptor && !roster && !torp) return;
		DF::DefenceWeapon& w = state.weapons[id];
		state.defends[id] = true;
		w.range = wd.range;
		w.period = Period(ParamNumber(cp, "fire_period", wd.reload));
		w.scan = Period(ParamNumber(cp, "scan_interval", 0));   // PARITY: the weapon's TargetCheckInterval; none: every step
		w.damage = wd.damages.Get(0);
		w.shots = std::max(1, static_cast<int32_t>(wd.projectilespershot));   // a salvo's later shots leave in later steps: not counted
		w.roster = roster;
		w.kind = (torp && !roster && !interceptor) ? DF::MissileKind::Torpedo : DF::MissileKind::Rocket;
		// PARITY: lua/sim/weapon.lua:808-809: off for floor(10 x period) - 1 ticks of the original's ten, and only where that is over 4
		const float offTicks = std::floor(10.0f * ParamNumber(cp, "fire_period", wd.reload) + ROUND) - 1.0f;
		if (ParamIs(cp, "disable_while_reloading", "1") && offTicks > 4.0f)
			w.releaseLead = std::max(0, w.period - Period(offTicks / 10.0f));
		if (ParamIs(cp, "target_reset_when_ready", "1")) w.releaseAfter = Period(0.5f);   // PARITY: DefaultProjectileWeapon.lua:922 WaitTicks(5)
		w.minRange = ParamNumber(cp, "range_min", 0) * static_cast<float>(SQUARE_SIZE);   // map units
		if (w.kind == DF::MissileKind::Torpedo) ReadInterceptor(w, wd);
		else if (RocketFlightOf(wd) != RocketFlight::None) ReadRocketFlight(w, wd);
	}

	// a missile defence's shot: given a second, kept a step
	void ReadRocketFlight(DF::DefenceWeapon& w, const WeaponDef& wd) const {
		const auto& cp = wd.customParams;
		const float sps = static_cast<float>(Core::Rate::StepsPerSecond());
		const RocketFlight flight = RocketFlightOf(wd);
		w.redirects = flight == RocketFlight::Redirect;
		w.launches = LaunchesInterceptor(wd);
		w.straight = flight == RocketFlight::Straight;
		w.tracks = flight == RocketFlight::Homing;
		w.flare = flight == RocketFlight::Flare;
		SetTurn(w, wd.turnrate);
		w.maxSpeed = ParamNumber(cp, "defence_speed_max", 0) / sps;
		w.speed = w.maxSpeed > 0 ? w.maxSpeed : wd.projectilespeed;
		w.accel = ParamNumber(cp, "defence_accel", 0) / (sps * sps);
		w.accelY = -ParamNumber(cp, "defence_fall", 0) / (sps * sps);
	}

	static void SetTurn(DF::DefenceWeapon& w, float radians) {   // a step
		const float turn = std::min(radians, math::PI);
		w.turnCos = math::cos(turn);
		w.turnSin = math::sin(turn);
	}

	// what its launched interceptors do in flight: given a second, kept a step
	void ReadInterceptor(DF::DefenceWeapon& w, const WeaponDef& wd) const {
		const auto& cp = wd.customParams;
		const float sps = static_cast<float>(Core::Rate::StepsPerSecond());
		w.seabedOnly = ParamIs(cp, "fires_from", "seabed");
		w.launches = LaunchesInterceptor(wd);
		w.tracks = ParamIs(cp, "steer", "1");
		SetTurn(w, wd.turnrate);
		w.speed = wd.projectilespeed;
		w.maxSpeed = ParamNumber(cp, "depthcharge_speed_max", 0) / sps;
		w.accelY = ParamNumber(cp, "depthcharge_accel", 0) / (sps * sps);
		w.lostAccel = ParamNumber(cp, "defence_lost_accel", 0) / (sps * sps);
		w.lostFall = ParamNumber(cp, "defence_lost_fall", 0) / (sps * sps);
		w.accelDelay = static_cast<int32_t>(std::floor(ParamNumber(cp, "depthcharge_accel_delay", 0) * sps + ROUND));
		w.waterSpeed = ParamNumber(cp, "depthcharge_water_speed", 0) / sps;
		w.waterSink = ParamNumber(cp, "depthcharge_sink", 0) / sps;
	}

	static DefenceRule* Self(lua_State* L) {
		DefenceRule* r = static_cast<DefenceRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static int LProjectileCreated(lua_State* L) {
		DefenceRule* r = Self(L);
		const int wd = luaL_checkint(L, 3);
		if (r != nullptr) r->ShotMade(luaL_checkint(L, 1), lua_isnumber(L, 2), lua_toint(L, 2), wd);
		return 0;
	}
	void ShotMade(int32_t pro, bool owned, int32_t by, int wd) {
		if (wd < 0 || static_cast<size_t>(wd) >= state.flareWeapons.size()) return;
		const int32_t owner = owned ? by : NONE;
		const int32_t ally = owned ? world.AllyTeam(owner) : NONE;
		if (state.isFlare[static_cast<size_t>(wd)]) state.FlareCreated(pro, ally, owner, wd);
		if (state.isCharge[static_cast<size_t>(wd)]) state.ChargeCreated(pro, ally, owner, wd);
		const MissileDef& m = missiles[static_cast<size_t>(wd)];
		if (m.known) state.MissileCreated(pro, ally, m.health, m.kind);
	}
	void ShotGone(int32_t pro) {
		state.MissileGone(pro);
		state.FlareGone(pro);
		state.ChargeGone(pro);
		state.InterceptorGone(pro);
	}

	static int LProjectileDestroyed(lua_State* L) {
		if (DefenceRule* r = Self(L)) r->ShotGone(luaL_checkint(L, 1));
		return 0;
	}

	static int LUnitCreated(lua_State* L) {
		DefenceRule* r = Self(L);
		const UnitDef* ud = r != nullptr ? unitDefHandler->GetUnitDefByID(luaL_checkint(L, 2)) : nullptr;
		if (ud == nullptr) return 0;
		std::vector<std::pair<int32_t, int32_t>> list;
		for (const UnitDefWeapon& w : ud->weapons) {
			if (w.def == nullptr) break;   // the Lua's UnitDefs list ends there
			list.emplace_back(static_cast<int32_t>(list.size()) + 1, w.def->id);
		}
		r->state.DefenderCreated(luaL_checkint(L, 1), list);
		return 0;
	}

	static int LAdopt(lua_State* L) {
		DefenceRule* r = Self(L);
		const int unit = luaL_checkint(L, 1);
		if (r == nullptr) return 0;
		for (const DF::Defender& d : r->state.defenders) if (d.unit == unit) return 0;
		return LUnitCreated(L);
	}

	static int LUnitDestroyed(lua_State* L) {
		if (DefenceRule* r = Self(L)) r->state.DefenderGone(luaL_checkint(L, 1));
		return 0;
	}

	static int LGameFrame(lua_State* L) {
		DefenceRule* r = Self(L);
		if (r == nullptr) return 0;
		const ScopedTimer timer(hashString(r->TimerName().c_str()));
		DF::Step(r->state, luaL_checkint(L, 1), r->values, r->world);
		lua_pushboolean(L, !r->world.entries.empty());
		return 1;
	}

	static void Field(lua_State* L, const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}

	static int LTake(lua_State* L) {
		DefenceRule* r = Self(L);
		if (r == nullptr) return 0;
		r->taken = true;
		lua_newtable(L);
		int at = 0;
		for (const Entry& e : r->world.entries) {
			lua_newtable(L);
			Field(L, "unit", static_cast<float>(e.unit));
			Field(L, "frame", static_cast<float>(e.step));
			if (e.kill) {
				lua_pushboolean(L, true);
				lua_setfield(L, -2, "kill");
			} else {
				Field(L, "target", static_cast<float>(e.target));
			}
			if (e.at) { Field(L, "x", e.x); Field(L, "z", e.z); }
			lua_rawseti(L, -2, ++at);
		}
		r->world.entries.clear();
		return 1;
	}

	static int LWatched(lua_State* L) {
		DefenceRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		int at = 0;
		for (size_t id = 0; id < r->missiles.size(); ++id) {
			if (!r->missiles[id].known && !(id < r->state.isFlare.size() && r->state.isFlare[id]) && !(id < r->state.isCharge.size() && r->state.isCharge[id])
				&& !(id < r->state.weapons.size() && r->state.weapons[id].launches)) continue;   // a flare-, charge- or interceptor-only def is watched too
			lua_pushnumber(L, static_cast<float>(id));
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	// DefenceApi.h
public:
	static DefenceRule* Live() {
		DefenceRule* r = static_cast<DefenceRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled()) ? r : nullptr;
	}
	DF::DefenceState& State() { return state; }
	bool Off(int32_t unit, int32_t step) const { return state.RosterOff(unit, step, values.extraSteps); }
	bool LetsGo(int32_t unit, int32_t step) const { return state.RosterLetsGo(unit, step, values.extraSteps); }

	// a silo's missile is no projectile: what the defence throws at it is told where it is
	int32_t FireAbm(int32_t unit, int32_t step, int32_t period, const float3& at) {
		std::vector<DF::Gun> flares;
		const int32_t shots = state.FireRoster(unit, step, period, &flares);
		const CUnit* u = unitHandler.GetUnit(unit);
		CKT1UnitScript* us = u != nullptr ? dynamic_cast<CKT1UnitScript*>(u->script) : nullptr;
		for (const DF::Gun& g : flares) {
			const int32_t many = std::max<int32_t>(1, state.weapons[static_cast<size_t>(g.weaponDef)].shots);
			for (int32_t k = 0; k < many; ++k) {
				if (us != nullptr) us->DefenceFlash(g.weapon - 1, k, &at);   // the engine counts weapons from 0
				DF::Interceptor i;   // as Core/Defence Step launches one: it drifts, and has no target to lose
				i.projectile = world.LaunchAt(unit, g.weapon, g.weaponDef, k, at, ZeroVector);
				if (i.projectile == NONE) continue;
				i.ally = world.AllyTeam(unit);
				i.launcher = unit;
				i.weaponDef = g.weaponDef;
				i.lost = true;
				float v[3];
				if (world.Motion(i.projectile, i.last, v)) i.wet = i.last[1] < 0;
				state.InterceptorCreated(i);
			}
		}
		return shots;
	}
	std::vector<DF::FlareAt> Flares() {
		std::vector<DF::FlareAt> out;
		for (const DF::Flare& flare : state.flares) {
			if (flare.weaponDef < 0 || static_cast<size_t>(flare.weaponDef) >= state.isFlare.size() || !state.isFlare[flare.weaponDef]) continue;
			DF::FlareAt a{flare.projectile, flare.ally, {0, 0, 0}, state.flareWeapons[static_cast<size_t>(flare.weaponDef)].radii[2], flare.redirected};
			if (world.MissilePosition(flare.projectile, a.at)) out.push_back(a);
		}
		return out;
	}
	void SetDrawn(const std::vector<DF::FlareAt>& flares) {
		for (const DF::FlareAt& a : flares)
			for (DF::Flare& flare : state.flares)
				if (flare.projectile == a.projectile) flare.redirected = a.drawn;
	}
	bool Aims(int32_t unit) const {
		const auto d = std::lower_bound(state.defenders.begin(), state.defenders.end(), unit, [](const DF::Defender& x, int32_t u) { return x.unit < u; });
		if (d == state.defenders.end() || d->unit != unit) return false;
		return std::any_of(d->guns.begin(), d->guns.end(), [this](const DF::Gun& g) { return g.target != NONE && state.weapons[static_cast<size_t>(g.weaponDef)].roster; });
	}

private:
	static int LShareOn(lua_State* L) {
		return 0;   // each gun has its own clock
	}

	static int LAbmReady(lua_State* L) {
		DefenceRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_pushnumber(L, r->state.RosterReady(luaL_checkint(L, 1)));
		return 1;
	}

	static int LSetAbmReady(lua_State* L) {
		DefenceRule* r = Self(L);
		if (r == nullptr) return 0;
		const int unit = luaL_checkint(L, 1);
		r->state.SetRosterReady(unit, lua_isnumber(L, 2) ? lua_toint(L, 2) : 0);
		return 0;
	}

	// a dev fixture's values: death threshold, extra steps
	static int LSetRules(lua_State* L) {
		if (DefenceRule* r = Self(L)) r->SetRules(luaL_checkfloat(L, 1), luaL_checkfloat(L, 2));
		return 0;
	}

	DF::StepValues values;
	std::map<std::string, float> firePeriod;   // unit code -> seconds
	std::vector<MissileDef> missiles;          // by weapon def id
	DF::DefenceState state;
	EngineWorld world;
	bool taken = false;                        // Lua takes the entries (development): they wait for it
};

} // namespace

namespace DefenceApi {
bool Active() { return DefenceRule::Live() != nullptr; }
int32_t AbmReady(int32_t unit) {
	DefenceRule* r = DefenceRule::Live();
	return r != nullptr ? r->State().RosterReady(unit) : 0;
}
bool AbmLooks(int32_t unit, int32_t step) { DefenceRule* r = DefenceRule::Live(); return r != nullptr && r->State().RosterLooks(unit, step); }
bool AbmOff(int32_t unit, int32_t step) { DefenceRule* r = DefenceRule::Live(); return r != nullptr && r->Off(unit, step); }
bool AbmLetsGo(int32_t unit, int32_t step) { DefenceRule* r = DefenceRule::Live(); return r != nullptr && r->LetsGo(unit, step); }
int32_t FireAbm(int32_t unit, int32_t step, int32_t period, const float (&at)[3]) {
	DefenceRule* r = DefenceRule::Live();
	return r != nullptr ? r->FireAbm(unit, step, period, float3(at[0], at[1], at[2])) : 0;
}
std::vector<Core::Defence::FlareAt> Flares() { DefenceRule* r = DefenceRule::Live(); return r != nullptr ? r->Flares() : std::vector<Core::Defence::FlareAt>(); }
void SetDrawn(const std::vector<Core::Defence::FlareAt>& flares) { if (DefenceRule* r = DefenceRule::Live()) r->SetDrawn(flares); }
bool Aims(int32_t unit) { const DefenceRule* r = DefenceRule::Live(); return r != nullptr && r->Aims(unit); }
} // namespace DefenceApi

KT1_REGISTER_SYSTEM(Defence, 4730, DefenceRule)

} // namespace KT1
