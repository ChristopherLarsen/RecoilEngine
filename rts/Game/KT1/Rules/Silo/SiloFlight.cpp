/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Silo: missiles in flight, interceptors, redirection, defence shots and impacts, as spc_silo.lua has them.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Defence/HoldFire.h"
#include <algorithm>
#include <cmath>

#include "Game/GameHelper.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Rules/Defence/DefenceApi.h"
#include "Game/KT1/Rules/PlantFall/PlantFallRule.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Silo/SiloRule.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Game/KT1/Rules/Common/Sides.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace SI = Core::Silo;

namespace {
constexpr float SLACK = 64;          // DESIGN (elmos added to a hit's search; spc_silo.lua)
constexpr float HEADING = 32768;     // DESIGN: the engine's heading units in half a turn

CUnit* Unit(int32_t id) { return id < 0 ? nullptr : unitHandler.GetUnit(static_cast<unsigned>(id)); }
float EngSin(float a) { return math::sin(a); }   // 07-018 review 4: the handed-in sine for Silo PositionAt/Lead
float EngCos(float a) { return math::cos(a); }
float EngAtan2(float y, float x) { return math::atan2(y, x); }

// Spring.GetUnitsInCylinder for a synced gadget: the quad field's order, no fakes
std::vector<int32_t> InCylinder(float x, float z, float radius) {
	std::vector<int32_t> out;
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, float3(x - radius, 0.0f, z - radius), float3(x + radius, 0.0f, z + radius));
	for (const CUnit* u : *q.units)
		if (u->pos.SqDistance2D(float3(x, 0.0f, z)) <= radius * radius && !Fakes::Is(u)) out.push_back(u->id);
	return out;
}
// DS-000159: the units whose collision volume a sphere of radius hi (map units) at the impact point reaches, beyond lo; ascending ids
std::vector<int32_t> InBlast(const float (&pos)[3], float lo, float hi, float mu) {
	const float3 at(pos[0], pos[1], pos[2]);
	std::vector<CUnit*> units;
	std::vector<CFeature*> features;
	quadField.GetUnitsAndFeaturesColVol(at, hi * mu + 1, units, features);   // DESIGN: 1 elmo more; InBlast decides the edge
	std::vector<int32_t> out;
	for (const CUnit* u : units)
		if (!Fakes::Is(u) && SI::InBlast(u->collisionVolume.GetPointSurfaceDistance(u, nullptr, at) / mu, lo, hi)) out.push_back(u->id);
	std::sort(out.begin(), out.end());
	return out;
}
// DS-000221: the wrecks and props the same sphere reaches; ascending ids
std::vector<int32_t> FeaturesInBlast(const float (&pos)[3], float lo, float hi, float mu) {
	const float3 at(pos[0], pos[1], pos[2]);
	std::vector<CUnit*> units;
	std::vector<CFeature*> features;
	quadField.GetUnitsAndFeaturesColVol(at, hi * mu + 1, units, features);   // DESIGN: 1 elmo more; InBlast decides the edge
	std::vector<int32_t> out;
	for (const CFeature* t : features)
		if (SI::InBlast(t->collisionVolume.GetPointSurfaceDistance(t, nullptr, at) / mu, lo, hi)) out.push_back(t->id);
	std::sort(out.begin(), out.end());
	return out;
}
// PORT08-2026-12-11: experimentals and air superiority fighters survive meeting an interceptor
bool Sturdy(const UnitDef& d) {
	const auto code = d.customParams.find("eco_code"), tier = d.customParams.find("eco_tier");
	if (tier != d.customParams.end() && tier->second == "4") return true;
	return code != d.customParams.end() && code->second.find("T3-AIR-FIGHT-") == 0;
}
} // namespace

SI::Trig Silo::EngTrig() { return {EngSin, EngCos, EngAtan2}; }

// PORT08-2026-12-11: an interceptor kills every enemy aircraft in flight that its step passes through; no heights
void Silo::KillAircraft(int32_t by, int32_t ally, float ax, float az, float bx, float bz) {
	constexpr float OVERKILL = 10;   // DESIGN (2026-12-11): times its max health
	const float px = bx - ax, pz = bz - az, pl = px * px + pz * pz;
	for (const int32_t id : InCylinder((ax + bx) / 2, (az + bz) / 2, std::sqrt(pl) / 2 + SLACK)) {
		const CUnit* u = Unit(id);
		if (u == nullptr || !u->unitDef->IsAirUnit() || !u->IsInAir() || Sturdy(*u->unitDef)) continue;
		const float at = pl > 0 ? std::max(0.0f, std::min(1.0f, ((u->pos.x - ax) * px + (u->pos.z - az) * pz) / pl)) : 0.0f;
		if (SI::Dist(ax + px * at, az + pz * at, u->pos.x, u->pos.z) <= u->radius) Damage(by, ally, false, id, u->maxHealth * OVERKILL);
	}
}

// the ground point near unit t for the drawn offset (-1 to 1), from its position and facing now (SPC-013 v5 R4)
void Silo::AimPoint(const CUnit& t, const SI::Def& missile, float rx, float rz, float& x, float& y, float& z) const {
	const float margin = state.values.margin * MU, spread = state.values.SpreadOf(missile);
	const float3& size = t.collisionVolume.GetScales();
	const float hx = size.x / 2 + margin, hz = size.z / 2 + margin;   // DESIGN: half the size
	const float ox = rx * hx * spread, oz = rz * hz * spread;
	const float a = static_cast<float>(t.heading) / HEADING * math::PI;
	x = t.pos.x + ox * math::cos(a) + oz * math::sin(a);
	y = t.pos.y;
	z = t.pos.z - ox * math::sin(a) + oz * math::cos(a);
}

// PARITY:lua/sim/weapons/DefaultProjectileWeapon.lua: the projectile is made at the muzzle bone of its rack (XSS0302 Projectile01 and
// Projectile02, UEL0001 Back_Upgrade_Muzzle). Ours: the weapon's muzzles; a commander's missile, its back socket; else the unit's middle
float3 Silo::Tube(const CUnit& u, int32_t weaponDef, int32_t tube, float3* way) const {
	if (u.script == nullptr || weaponDef < 0) return u.pos;
	int piece = -1;   // DESIGN: -1 none
	for (int p = 0; p < static_cast<int>(u.script->pieces.size()); ++p)
		if (const LocalModelPiece* at = u.script->pieces[p]; at != nullptr && at->original->name == "socket_back") piece = p;
	if (const auto* script = dynamic_cast<const CKT1UnitScript*>(u.script); piece < 0 && script != nullptr)
		for (size_t i = 0; i < u.weapons.size() && piece < 0; ++i)
			if (u.weapons[i]->weaponDef->id == weaponDef) piece = script->TubePiece(static_cast<int>(i), tube);
	float3 pos, dir = FwdVector;
	if (piece < 0 || !u.script->GetEmitDirPos(piece, pos, dir)) return u.pos;
	if (way != nullptr) *way = u.GetObjectSpaceVec(dir);
	return u.GetObjectSpacePos(pos);
}

// the projectile is made when the launch is over: from where the launcher has its tube by then
void Silo::LeaveTubes(int32_t f) {
	for (const int32_t id : state.missiles) {
		Missile& m = state.all[id];
		if (!m.waits || !m.Alive() || f < m.launchFrame) continue;
		const CUnit* u = Unit(m.owner);
		if (u == nullptr) { m.waits = false; continue; }
		const float3 at = Tube(*u, state.Of(m.def).weaponDef, m.tube);
		SI::Leave(m, at.x, at.y, at.z, MU);
	}
}

void Silo::PickAim(int32_t f) {
	for (const int32_t id : state.missiles) {
		Missile& m = state.all[id];
		if (!m.aim || !m.Alive() || f < m.launchFrame) continue;
		const CUnit* t = Unit(m.aim->unit);
		if (t != nullptr && !t->isDead) {
			AimPoint(*t, state.Of(m.def), m.aim->rx, m.aim->rz, m.x, m.y, m.z);
			m.dist = SI::Dist(m.sx, m.sz, m.x, m.z) / MU;
			if (!SI::Route(m, state.Of(m.def), EngTrig(), FPS, MU, [] { return gsRNG.NextFloat(); })) m.hitFrame = m.launchFrame + SI::Frames(m.dist / state.values.tacticalSpeed, FPS);
		}
		m.aim.reset();
	}
}

void Silo::Damage(int32_t owner, int32_t ally, bool friendly, int32_t id, float damage) {
	CUnit* u = Unit(id);
	if (!(damage > 0) || u == nullptr || u->isDead || !SI::Hits(friendly, Sides::Same(u->allyteam, ally))) return;
	DamageArray d;
	d.Set(u->armorType, damage);
	const Core::Damage::AreaHit area(id);
	u->DoDamage(d, ZeroVector, Unit(owner), -1, -1);   // KT1 lint: allow direct-write,number-label as Spring.AddUnitDamage; no weapon
}

// DS-000217: a silo missile is no engine projectile, so its impact tells the explosion's listeners itself (stuns, felling),
// before its damage as the engine does. Not the engine's explosion: that would damage the units twice and draw a second blast.
void Silo::Report(const Missile& m, const Def& d, const float (&pos)[3], float radius) {
	const WeaponDef* wd = d.weaponDef >= 0 ? weaponDefHandler->GetWeaponDefByID(d.weaponDef) : nullptr;
	if (wd == nullptr) return;
	const DamageArray none(0.0f);
	CExplosionParams p = {
		.pos = float3(pos[0], pos[1], pos[2]),
		.dir = -UpVector,
		.damages = none,
		.weaponDef = wd,
		.owner = Unit(m.owner),
		.hitObject = ExplosionHitObject(),
		.craterAreaOfEffect = 0.0f,
		.damageAreaOfEffect = radius * MU,
		.edgeEffectiveness = 1.0f,   // DESIGN: full damage to the edge
		.explosionSpeed = 0.0f,
		.gfxMod = 1.0f,              // DESIGN: unused
		.maxGroundDeformation = 0.0f,
		.impactOnly = false,
		.ignoreOwner = false,
		.damageGround = false,
		.projectileID = static_cast<uint32_t>(-1),
	};
	SimHookCalls::Explosion(wd->id, wd, p);
}

// DS-000221 (PARITY:faf DamageArea.lua): every prop and wreck in the blast takes the full damage; no side, no bubble shelters it
void Silo::DamageFeatures(int32_t owner, const Def& d, const float (&pos)[3], float lo, float hi, float damage) {
	if (!(damage > 0)) return;
	const DamageArray all(damage);
	for (const int32_t id : FeaturesInBlast(pos, lo, hi, MU)) {
		CFeature* t = featureHandler.GetFeature(id);   // an earlier one's fall may have removed it
		if (t != nullptr) t->DoDamage(all, ZeroVector, Unit(owner), d.weaponDef, -1);   // KT1 lint: allow direct-write,number-label as the engine's explosion does; no projectile
	}
}

// one band: a unit within the inner radius takes both zones (SPC-002 v3 R5); an instant strategic band bypasses the bubbles, a slow one is met by them
// (SI::Zone::Slow); both hit every side whatever the def's friendly flag says (PARITY:SPC-013-F, NukeDamage.lua:31, 46, 49)
void Silo::Deliver(const SI::Wave& w, const SI::Band& b) {
	const Def& d = state.Of(w.def);
	const SI::Zone& zone = b.inner ? d.inner : d.outer;
	const float pos[3] = {w.x, w.y, w.z};
	const int32_t owner = Unit(w.owner) != nullptr ? w.owner : -1;   // DESIGN: -1 none
	const float base = *zone.d;
	const bool slow = zone.Slow();
	ShieldsApi::Nuclear(!slow);
	ShieldsApi::CargoOpen(true);   // V19: a slow warhead too
	int32_t blast = 0;
	if (slow) {
		const int32_t ally = Core::Shields::EVERY_ARMY;   // PARITY: NukeDamage.lua:46, 49: damageAllies true, so every army's bubbles
		blast = b.area ? ShieldsApi::Blast(pos, b.hi * MU, base, ally, owner) : ShieldsApi::Ring(pos, b.lo * MU, b.hi * MU, base, ally, owner);
	}
	for (const int32_t id : InBlast(pos, b.lo, b.hi, MU)) {
		const float damage = slow ? ShieldsApi::Shelter(blast, id, base) : base;
		Damage(w.owner, w.ally, true, id, damage);   // only a tactical hit reads the def's friendly flag
	}
	ShieldsApi::Nuclear(false);
	ShieldsApi::CargoOpen(false);
	DamageFeatures(w.owner, d, pos, b.lo, b.hi, base);
}

bool Silo::Pulse(SI::Wave& w, int32_t f) {
	while (!w.due.empty() && w.due.front().at <= f) {
		const SI::Band b = w.due.front();
		w.due.erase(w.due.begin());
		Deliver(w, b);
	}
	return w.due.empty();
}

void Silo::Waves(int32_t f) {
	std::vector<SI::Wave> list;
	list.swap(state.waves);
	for (SI::Wave& w : list) if (!Pulse(w, f)) state.waves.push_back(std::move(w));
}

// the damage of a hit at the target (CMB-006)
void Silo::Hit(const Missile& m) {
	const Def& d = state.Of(m.def);
	if (m.kind == static_cast<int32_t>(SI::Kind::Tactical)) {
		const float pos[3] = {m.x, SI::BurstHeight(CGround::GetHeightReal(m.x, m.z)), m.z};
		if (m.splitChild) {   // 07-078: split damage through the bubbles, like Deliver's area band; ordinary, no pierce
			const float radius = d.splitRadius.value_or(0), damage = d.splitDamage.value_or(0);
			Report(m, d, pos, radius);
			// PARITY: its launcher gone, the missile itself did it (lua/sim/Projectile.lua:341-347): the bubbles spill still
			const int32_t blast = ShieldsApi::Blast(pos, radius * MU, damage, m.ally, m.owner);
			for (const int32_t id : InBlast(pos, -1, radius, MU)) Damage(m.owner, m.ally, d.friendly, id, ShieldsApi::Shelter(blast, id, damage));   // DESIGN: -1 the centre too
			DamageFeatures(m.owner, d, pos, -1, radius, damage);   // DESIGN: -1 the centre too
			return;
		}
		Report(m, d, pos, d.radius);
		for (const int32_t id : InBlast(pos, -1, d.radius, MU)) Damage(m.owner, m.ally, d.friendly, id, d.damage);   // DESIGN: -1 the centre too
		DamageFeatures(m.owner, d, pos, -1, d.radius, d.damage);   // DESIGN: -1 the centre too
		return;
	}
	const int32_t f = gs->GetLuaSimFrame();
	SI::Wave w;
	w.x = m.x; w.y = SI::BurstHeight(CGround::GetHeightReal(m.x, m.z)); w.z = m.z;
	w.def = m.def;
	w.owner = m.owner;
	w.ally = m.ally;
	w.due = SI::Bands(d, f, FPS);
	const float pos[3] = {w.x, w.y, w.z};
	Report(m, d, pos, 0);   // radius 0: a nuclear weapon has no damage radius of its own (PARITY:faf); its force ring fells the trees
	if (PlantFall* trees = PlantFall::Find()) trees->Impact(w.x, w.z, SI::NUKE_FELL * MU, d.weaponDef, true, f);
	if (!Pulse(w, f)) state.waves.push_back(std::move(w));
}

// SPC-011 v3 (07-003): a redirector sends an enemy missile of an affected kind back at its launcher once within range
void Silo::Redirect(int32_t id, Missile& m, int32_t f) {
	std::erase_if(state.redirectReady, [](const auto& x) { return Unit(x.first) == nullptr; });
	const bool tactical = m.kind == static_cast<int32_t>(SI::Kind::Tactical);
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		const Def& r = state.Of(u->unitDef->id);
		if (!r.redirectRange || teamHandler.AlliedTeams(u->team, m.team)) continue;
		const auto ready = state.redirectReady.find(u->id);
		if (f < (ready != state.redirectReady.end() ? ready->second : 0) || !u->CanUpdateWeapons() || !u->activated) continue;
		if (!(tactical ? r.redirectTactical : r.redirectStrategic)) continue;
		float mx, mz;
		SI::PositionAt(m, f, state.Of(m.def).zigMu.value_or(0.0f), FPS, MU, EngSin, mx, mz);
		if (SI::Dist(u->pos.x, u->pos.z, mx, mz) / MU > *r.redirectRange) continue;
		const CUnit* launcher = Unit(m.owner);
		const bool gone = launcher == nullptr || launcher->isDead;   // R2: it is turned all the same and dies when the climb ends (Missiles)
		const float fromX = m.x, fromZ = m.z;
		const float toX = gone ? fromX : launcher->pos.x, toZ = gone ? fromZ : launcher->pos.z;
		const SI::FlightDef& w = state.Of(m.def).flight;
		const float speed = w.Set() ? *w.top : tactical ? state.values.tacticalSpeed : state.values.strategicSpeed;
		const int32_t least = SI::Frames(SI::REDIRECT_CLIMB_S, FPS) + 1;   // DESIGN: no hit before the climb is over
		if (!SI::RedirectBack(m, r, f, mx, mz, u->pos.x, u->pos.z, toX, toZ, speed, FPS, MU, least)) continue;
		redirected.push_back({u->id, id, mx, mz, fromX, fromZ, toX, toZ});
		state.redirectReady[u->id] = f + SI::Frames(r.redirectPeriod, FPS);     // R3, R4
		return;
	}
}

float Silo::InterceptorDamage(const CUnit& u) const {
	for (const UnitDefWeapon& w : u.unitDef->weapons) {
		if (w.def == nullptr) continue;
		if (const float damage = w.def->damages.Get(0); damage > 0) return damage;
		break;
	}
	return state.Of(u.unitDef->id).damage;   // DESIGN: a pack that carries it as the silo def's damage
}

bool Silo::InterceptorTube(int32_t unit, float3& out, float3& way, float3& front) const {
	const CUnit* u = Unit(unit);
	if (u == nullptr) return false;
	const auto& all = u->unitDef->weapons;
	const auto w = std::find_if(all.begin(), all.end(), [](const UnitDefWeapon& x) { return x.def != nullptr; });
	way = UpVector;
	front = u->frontdir;
	out = Tube(*u, w != all.end() ? w->def->id : -1, 0, &way);   // DESIGN: -1 none
	return true;
}

// SPC-003 v3 R1, R6: one defence looks for a missile and fires at the closest it can reach (PARITY: faf-re ai/CAiAttackerImpl.cpp:1645-1651)
void Silo::Defend(int32_t f, int32_t unit, int32_t after) {
	const CUnit* u = Unit(unit);
	SI::SiloUnit& s = state.silos[unit];
	const Def& d = state.Of(s.def);
	if (u == nullptr || !u->CanUpdateWeapons() || !Core::Defence::AutoIntercepts(u->fireState)) return;   // DS-000024
	SI::Closest pick;
	for (const int32_t id : state.missiles) {
		const Missile& m = state.all[id];
		if (!SI::Hittable(m, f, after) || m.ShotAtBy(unit) || teamHandler.AlliedTeams(u->team, m.team)) continue;
		float mx, mz;
		SI::PositionAt(m, f, state.Of(m.def).zigMu.value_or(0.0f), FPS, MU, EngSin, mx, mz);
		const float dist = SI::Dist(u->pos.x, u->pos.z, mx, mz) / MU;
		if (dist <= d.rmax + SI::EPS) pick.Offer(id, dist);
	}
	if (pick.id == 0 || s.store < 1 || f < s.readyAt) return;
	Missile& m = state.all[pick.id];
	float mx, mz;
	SI::PositionAt(m, f, state.Of(m.def).zigMu.value_or(0.0f), FPS, MU, EngSin, mx, mz);
	s.store = s.store - 1;
	Publish(unit);
	s.readyAt = f + Core::UnitScript::Frames(d.firePeriod, Core::Rate::StepsPerSecond());   // as a gun's fire period (SIM-10HZ C1)
	SI::Icpt i;
	i.hx = mx - u->pos.x;
	i.hz = mz - u->pos.z;
	const float l = std::sqrt(i.hx * i.hx + i.hz * i.hz);
	if (l > SI::EPS) { i.hx = i.hx / l; i.hz = i.hz / l; }
	else { i.hx = 1; i.hz = 0; }
	i.by = unit;
	i.team = u->team;
	i.ally = u->allyteam;
	i.target = pick.id;
	i.x = i.sx = u->pos.x;
	i.z = i.sz = u->pos.z;
	i.launchFrame = f;
	i.spec = d.icpt;
	i.damage = InterceptorDamage(*u);
	m.icpt = state.nextIcpt++;
	state.allIcpt[m.icpt] = i;
	state.interceptors.push_back(m.icpt);
	m.shooters.push_back(unit);
}

void Silo::Engage(int32_t f) {
	const int32_t after = SI::Frames(state.values.interceptableAfter, FPS);
	const bool any = std::any_of(state.missiles.begin(), state.missiles.end(), [&](int32_t id) { return SI::Hittable(state.all[id], f, after); });
	if (!any) return;
	std::vector<int32_t> ids;
	for (const auto& [u, s] : state.silos)
		if (state.Of(s.def).kind == static_cast<int32_t>(SI::Kind::Interceptor)) ids.push_back(u);
	for (const int32_t u : ids) Defend(f, u, after);
}

// SPC-003 v3 R5: one step of an interceptor's flight; true: it ended
bool Silo::FlyOne(int32_t f, int32_t, SI::Icpt& i) {
	constexpr int32_t HIT = 1, MISSED = 2;   // DESIGN: the result's codes (1 hit, 2 its missile ended first)
	const SI::Values& E = state.values;
	Missile& m = state.all[i.target];
	i.lastFrame = f;
	if (!m.Alive()) { i.result = MISSED; return true; }
	const float accel = i.spec.accel.value_or(E.accel), vmax = i.spec.speed.value_or(E.speedMax);
	const float turn = i.spec.turn.value_or(E.turnRate) * math::DEG_TO_RAD / FPS;
	i.speed = std::min(vmax, i.speed + accel / FPS);
	const float step = i.speed * MU / FPS;
	float mx, mz;
	const float zigMu = state.Of(m.def).zigMu.value_or(0.0f);   // 07-018
	SI::PositionAt(m, f, zigMu, FPS, MU, EngSin, mx, mz);
	float aimx = mx, aimz = mz;
	if (i.spec.lead) SI::Lead(m, i, f, accel, vmax, MU, FPS, zigMu, EngSin, aimx, aimz);
	const float want = math::atan2(aimz - i.z, aimx - i.x);
	float cur = math::atan2(i.hz, i.hx);
	const float full = 2 * math::PI, off = want - cur + math::PI;           // DESIGN: a whole turn
	float d = (off - math::floor(off / full) * full) - math::PI;
	if (d > turn) d = turn;
	else if (d < -turn) d = -turn;
	cur = cur + d;
	i.hx = math::cos(cur);
	i.hz = math::sin(cur);
	const float ox = i.x, oz = i.z;
	i.x = ox + i.hx * step;
	i.z = oz + i.hz * step;
	KillAircraft(i.by, i.ally, ox, oz, i.x, i.z);
	// the closest point of this step's path to the missile (a fast interceptor must not jump over it)
	const float px = i.x - ox, pz = i.z - oz, pl = px * px + pz * pz;
	const float at = pl > 0 ? std::max(0.0f, std::min(1.0f, ((mx - ox) * px + (mz - oz) * pz) / pl)) : 0.0f;
	if (SI::Dist(ox + px * at, oz + pz * at, mx, mz) > E.hitRadius * MU) return false;
	// 07-026 (CMB-015 v1 R4): the hit takes the interceptor weapon's damage off the missile; it is intercepted only at 0 or below
	const CUnit* b = Unit(i.by);
	const float damage = SI::ShotDamage(i.damage, b != nullptr ? InterceptorDamage(*b) : 0.0f);
	if (SI::DamageMissile(m, damage, SI::Dead::Intercepted)) {
		m.icptFrame = f;
		m.icptX = mx;
		m.icptZ = mz;
	} else {   // it flies on: another interceptor may engage it again
		m.Leave(i.by);
		if (m.shooters.empty()) m.icpt = 0;
	}
	i.result = HIT;
	i.x = mx;
	i.z = mz;
	return true;
}

void Silo::Fly(int32_t f) {
	std::erase_if(state.interceptors, [&](int32_t id) { return FlyOne(f, id, state.allIcpt[id]); });
}

// CMB-015 R3: the defence shots in flight. 07-026 (CMB-015 v1 R4): each takes its weapon's damage off the missile; it is shot down
// only at 0 or below. A survivor's shot is spent (DamageMissile), and the defence fires again after its period
void Silo::ShotStep(Missile& m, int32_t f) const {
	const auto arrives = [&m, f](SI::Shot& sh) {
		const float dx = m.gx - sh.x, dz = m.gz - sh.z;
		const float d = std::sqrt(dx * dx + dz * dz);
		if (d <= sh.speed) {
			sh.x = m.gx;
			sh.z = m.gz;
			sh.frame = f;
			return true;
		}
		sh.x = sh.x + dx / d * sh.speed;
		sh.z = sh.z + dz / d * sh.speed;
		return false;
	};
	const auto damage = [this](const SI::Shot& sh) {
		const CUnit* b = Unit(sh.by);
		return SI::ShotDamage(sh.damage, b != nullptr ? state.Of(b->unitDef->id).abmDamage : 0.0f);
	};
	if (m.shot && arrives(*m.shot)) SI::DamageMissile(m, damage(*m.shot), SI::Dead::ShotDown);
	for (size_t k = 0; k < m.more.size() && m.Alive();) {
		if (arrives(m.more[k])) SI::DamageByMore(m, k, damage(m.more[k]));
		else ++k;
	}
	if (m.Alive() && !m.shot && !m.more.empty()) {   // the next one is drawn
		m.shot = m.more.front();
		m.more.erase(m.more.begin());
	}
}

// a flare draws a silo's missiles as it draws the other rockets, whichever kind it was thrown at
void Silo::Flares(int32_t f) {
	std::vector<Core::Defence::FlareAt> flares = DefenceApi::Flares();
	if (flares.empty()) return;
	SI::DrawToFlares(state, flares, f, FPS, MU, EngSin, [] { return gsRNG.NextFloat(); }, Sides::Same);
	DefenceApi::SetDrawn(flares);
}

void Silo::Missiles(int32_t f) {
	std::vector<Missile> born;   // 07-078: split children, placed once the backward walk is done
	for (size_t i = state.missiles.size(); i > 0; --i) {
		const int32_t id = state.missiles[i - 1];
		Missile& m = state.all[id];
		if (anyRedirect && !m.redirected && !m.Drawn() && m.icpt == 0 && !m.shot && m.Alive() && f >= m.launchFrame) Redirect(id, m, f);   // SPC-011 R6
		const bool orphan = m.redirected && SI::Orphaned(m, f, SI::Frames(SI::REDIRECT_CLIMB_S, FPS), Unit(m.owner) != nullptr && !Unit(m.owner)->isDead);
		if (orphan) m.dead = static_cast<int32_t>(SI::Dead::ShotDown);   // SPC-011 v3 case H
		if (m.kind == static_cast<int32_t>(SI::Kind::Tactical) && f >= m.launchFrame) {
			const float prev[2] = {m.gx, m.gz};
			const bool had = m.hasG;
			SI::PositionAt(m, f, state.Of(m.def).zigMu.value_or(0.0f), FPS, MU, EngSin, m.gx, m.gz);
			m.hasG = true;
			// silo-tml-bubble: an enemy bubble stops a tactical missile where it enters (the original's shield OnCollisionCheck;
			// only strategic missiles pass); it is absorbed there and never reaches its target
			const float at[2] = {m.gx, m.gz};
			const Def& md = state.Of(m.def);
			const float amount = m.splitChild ? md.splitDamage.value_or(0) : md.damage;
			// a missile whose height is known goes over a bubble it does not touch
			const std::optional<float> before = SI::HeightAt(m, f - 1, FPS), now = SI::HeightAt(m, f, FPS);
			const float heights[2] = {before.value_or(0), now.value_or(0)};
			if (had && m.Alive() && ShieldsApi::MissileStop(prev, at, m.ally, Unit(m.owner) != nullptr ? m.owner : -1, amount, now ? heights : nullptr))
				m.dead = static_cast<int32_t>(SI::Dead::Hit);
		}
		if (m.Alive() && m.Drawn() && f >= m.killAt) m.dead = static_cast<int32_t>(SI::Dead::ShotDown);   // before its hit: a drawn one never lands
		if ((m.shot || !m.more.empty()) && m.Alive()) ShotStep(m, f);
		if (m.Alive() && f >= m.hitFrame) {
			m.dead = static_cast<int32_t>(SI::Dead::Hit);
			Hit(m);
		}
		if (m.Alive()) continue;
		m.deadFrame = f;
		if (!orphan && (m.dead == static_cast<int32_t>(SI::Dead::Intercepted) || m.dead == static_cast<int32_t>(SI::Dead::ShotDown))) {   // 07-078: a hit or a redirect never splits
			float mx, mz;
			SI::PositionAt(m, f, state.Of(m.def).zigMu.value_or(0.0f), FPS, MU, EngSin, mx, mz);
			std::vector<Missile> kids = SI::SplitChildren(m, state.Of(m.def), f, mx, mz, state.values.tacticalSpeed, FPS, MU);
			for (Missile& c : kids) born.push_back(std::move(c));
		}
		state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i - 1));
		ended.push_back({m.kind, m.dead, m.owner});
	}
	for (Missile& c : born) {
		const int32_t id = state.nextMissile++;
		state.all[id] = std::move(c);
		state.missiles.push_back(id);
	}
}

// CMB-015 R1, R2: a defence takes the nearest missile in range with a place free for one more shooter, keeps it until it is gone or
// out of reach (while it reloads too, PARITY:engine, unless its guns are off then), and fires at it whenever it is ready
void Silo::Defences(int32_t f) {
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		const Def& a = state.Of(u->unitDef->id);
		if (!a.abmRange) continue;
		// how far a tactical missile of another side is; below 0: it can't be shot at
		const auto reach = [&](const Missile& m) {
			if (m.kind != static_cast<int32_t>(SI::Kind::Tactical) || !m.Alive() || m.redirected || Sides::Same(m.ally, u->allyteam) || !m.hasG || f < m.launchFrame) return -1.0f;
			const float dist = SI::Dist(u->pos.x, u->pos.z, m.gx, m.gz);
			return dist <= *a.abmRange ? dist : -1.0f;
		};
		const bool off = DefenceApi::AbmOff(u->id, f);   // PARITY: DisableWhileReloading: it takes no other missile
		const bool letsGo = DefenceApi::AbmLetsGo(u->id, f);   // PARITY: TargetResetWhenReady
		Missile* held = nullptr;
		for (const int32_t id : state.missiles) {
			Missile& m = state.all[id];
			if (!m.ShotAtBy(u->id)) continue;
			if (letsGo || reach(m) < 0) m.Leave(u->id);
			else held = &m;
		}
		if (off) continue;
		if (!u->CanUpdateWeapons() || !Core::Defence::AutoIntercepts(u->fireState)) continue;
		if (held == nullptr) {
			if (!DefenceApi::AbmLooks(u->id, f) || DefenceApi::Aims(u->id)) continue;   // it shoots at a missile of the other kind
			float heldD = 0;
			for (const int32_t id : state.missiles) {
				Missile& m = state.all[id];
				if (!m.HasPlace()) continue;
				const float dist = reach(m);
				if (dist >= 0 && (held == nullptr || dist < heldD)) { held = &m; heldD = dist; }
			}
			if (held == nullptr) continue;
			held->shooters.push_back(u->id);
		}
		const float at[3] = {held->gx, SI::HeightAt(*held, f, FPS).value_or(u->pos.y), held->gz};
		const int32_t shots = DefenceApi::FireAbm(u->id, f, a.abmPeriod, at);
		if (shots == 0) continue;
		SI::Shot s;
		s.by = u->id;
		s.ally = u->allyteam;
		s.frame = f;
		s.sx = s.x = u->pos.x;
		s.sz = s.z = u->pos.z;
		s.speed = a.abmSpeed;
		s.damage = a.abmDamage;
		for (int32_t k = 0; k < shots; ++k) {
			if (held->shot) held->more.push_back(s);
			else held->shot = s;
		}
	}
}

} // namespace KT1
