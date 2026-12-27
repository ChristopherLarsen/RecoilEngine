/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles: see ProjectilesWorld.h. Each function reads what the Lua function it stands for reads.

#include "ProjectilesWorld.h"

#include <algorithm>

#include "Game/KT1/Host/Fakes.h"
#include "Map/Ground.h"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/SupComSimSwitch.h"

namespace KT1::ProjectilesSide {

using Core::Projectiles::NONE;
using Core::Projectiles::ShotTarget;

namespace {

CProjectile* Shot(int32_t pro) { return projectileHandler.GetProjectileBySyncedID(pro); }
CUnit* UnitOf(int32_t unit) { return unit >= 0 ? unitHandler.GetUnit(unit) : nullptr; }
void Put(EngineWorld::V3& out, const float3& v) { out = {v.x, v.y, v.z}; }
float Clamped(float v) { return std::clamp(v, -MAX_UNIT_SPEED, MAX_UNIT_SPEED); }

} // namespace

bool EngineWorld::ShotPosition(int32_t pro, V3& p) {
	const CProjectile* s = Shot(pro);
	if (s != nullptr) Put(p, s->pos);
	return s != nullptr;
}
bool EngineWorld::ShotVelocity(int32_t pro, V3& v) {
	const CProjectile* s = Shot(pro);
	if (s != nullptr) Put(v, s->speed);
	return s != nullptr;
}
void EngineWorld::SetShotVelocity(int32_t pro, const V3& v) {   // Spring.SetProjectileVelocity
	CProjectile* s = Shot(pro);
	if (s != nullptr) s->SetVelocityAndSpeed(float3(Clamped(v.x), Clamped(v.y), Clamped(v.z)));
}
void EngineWorld::StepShotVelocity(int32_t pro, const V3& v, float ceiling) {
	CProjectile* s = Shot(pro);
	if (s != nullptr) s->StepVelocity(float3(Clamped(v.x), Clamped(v.y), Clamped(v.z)), ceiling);
}
void EngineWorld::SetShotGravity(int32_t pro, float g) {
	CProjectile* s = Shot(pro);
	if (s != nullptr) s->mygravity = g;
}
bool EngineWorld::ShotSpent(int32_t pro) {   // CLaserProjectile::CollisionCommon
	const CProjectile* s = Shot(pro);
	return s != nullptr && s->weapon && !s->hitscan && !s->checkCol;
}
int32_t EngineWorld::ShotTtl(int32_t pro) {   // DS-000039
	const CProjectile* s = Shot(pro);
	if (s == nullptr || !s->weapon) return -1;
	return static_cast<const CWeaponProjectile*>(s)->GetTimeToLive();
}
void EngineWorld::SetShotTtl(int32_t pro, int32_t steps) {
	CProjectile* s = Shot(pro);
	if (s != nullptr && s->weapon) static_cast<CWeaponProjectile*>(s)->SetTimeToLive(steps);
}
ShotTarget EngineWorld::TargetOf(int32_t pro) {   // Spring.GetProjectileTarget
	ShotTarget t;
	const CProjectile* s = Shot(pro);
	if (s == nullptr || !s->weapon) return t;
	const CWeaponProjectile* w = static_cast<const CWeaponProjectile*>(s);
	const CWorldObject* object = w->GetTargetObject();
	if (object == nullptr) {
		const float3& g = w->GetTargetPos();
		t.ground = V3{g.x, g.y, g.z};
	} else if (dynamic_cast<const CUnit*>(object) != nullptr) {
		t.unit = object->id;
	}
	return t;
}
int32_t EngineWorld::Retarget(int32_t pro) {
	const CProjectile* s = Shot(pro);
	if (s == nullptr || !s->weapon) return Core::Projectiles::NONE;
	const WeaponDef* wd = static_cast<const CWeaponProjectile*>(s)->GetWeaponDef();
	const CUnit* owner = UnitOf(s->GetOwnerID());
	if (owner == nullptr || owner->isDead) return Core::Projectiles::NONE;
	for (const CWeapon* w: owner->weapons) {
		if (w->weaponDef != wd) continue;
		const SWeaponTarget& t = w->GetCurrentTarget();
		if (t.type == Target_Unit && t.unit != nullptr && !t.unit->isDead) return t.unit->id;
	}
	return Core::Projectiles::NONE;
}
bool EngineWorld::LauncherGone(int32_t pro) {
	const CProjectile* s = Shot(pro);
	const CUnit* owner = s != nullptr ? UnitOf(s->GetOwnerID()) : nullptr;
	return owner == nullptr;   // one that is dying still answers
}
bool EngineWorld::UnitValid(int32_t unit) { return UnitOf(unit) != nullptr; }
bool EngineWorld::UnitDead(int32_t unit) {
	const CUnit* u = UnitOf(unit);
	return u == nullptr || u->isDead;
}
bool EngineWorld::UnitPosition(int32_t unit, V3& p) {
	const CUnit* u = UnitOf(unit);
	if (u != nullptr) Put(p, u->pos);
	return u != nullptr;
}
bool EngineWorld::UnitMid(int32_t unit, V3& p) {
	const CUnit* u = UnitOf(unit);
	if (u != nullptr) Put(p, u->midPos);
	return u != nullptr;
}
bool EngineWorld::UnitVelocity(int32_t unit, V3& v) {
	const CUnit* u = UnitOf(unit);
	if (u != nullptr) Put(v, u->speed);
	return u != nullptr;
}
int32_t EngineWorld::AllyTeam(int32_t unit) {
	const CUnit* u = UnitOf(unit);
	return u != nullptr ? u->allyteam : NONE;
}
float EngineWorld::Radius(int32_t unit) { return UnitOf(unit)->radius; }
float EngineWorld::Heading(int32_t unit) { return static_cast<float>(UnitOf(unit)->heading); }
void EngineWorld::UnitBox(int32_t unit, float& sx, float& sy, float& sz, float& cy, float& cz) {
	const CUnit* u = UnitOf(unit);
	const float3& s = u->collisionVolume.GetScales();
	const float3& o = u->collisionVolume.GetOffsets();
	sx = s.x;
	sy = s.y;
	sz = s.z;
	cy = u->relMidPos.y + o.y;   // the centre from pos: mid position plus volume offset
	// PARITY:Projectile.lua OnTrackTargetGround: CollisionOffsetY is the box's bottom. The centre put half the aims above the target.
	static const SupComSimSwitch::Switch fromBottom{"SupComAimBoxBottom", true};
	if (fromBottom) cy = Core::Projectiles::BoxBottom(cy, sy);
	cz = u->relMidPos.z + o.z;
}
bool EngineWorld::Passable(int32_t unit) {
	const CUnit* u = UnitOf(unit);
	return u != nullptr && passable[u->unitDef->id];
}
void EngineWorld::UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) {
	out.clear();
	QuadFieldQuery q;
	quadField.GetUnitsExactMid(q, float3(x - r, 0.0f, z - r), float3(x + r, 0.0f, z + r));
	const float3 c(x, 0.0f, z);
	for (const CUnit* u : *q.units)
		if (!Fakes::Is(u) && u->midPos.SqDistance2D(c) <= r * r) out.push_back(u->id);
}
bool EngineWorld::Collides(int32_t unit) { return UnitOf(unit)->HasCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES); }
void EngineWorld::SetCollides(int32_t unit, bool on) {
	UnitOf(unit)->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, on);
}
float EngineWorld::Ground(float x, float z) { return CGround::GetHeightReal(x, z, true); }
float EngineWorld::Random() { return gsRNG.NextFloat(); }
void EngineWorld::Detonate(int32_t pro) {
	CProjectile* s = Shot(pro);
	if (s != nullptr && s->weapon && !s->deleteMe) s->Collision();
}

} // namespace KT1::ProjectilesSide
