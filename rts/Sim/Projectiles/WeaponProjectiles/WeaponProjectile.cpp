/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Lua/SupComTargeting.h"
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "Sim/Misc/GlobalSynced.h"
#include "Game/GameHelper.h"
#include "Map/Ground.h"
#include "Game/KT1/Core/Projectiles/SweptHit.h" // KT1 hook: segment versus projectile (07-042)
#include "Sim/Misc/GlobalConstants.h"
#include "Rendering/Colors.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/InterceptHandler.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Matrix44f.h"
#include "System/SpringMath.h"
#include "System/creg/DefTypes.h"

#include "System/Misc/TracyDefs.h"
#include "Game/KT1/Core/Projectiles/EndKind.h"
#include "Game/KT1/Core/Targeting/Blacklist.h" // KT1 hook: how a shot counts as a miss

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;


CR_BIND_DERIVED_INTERFACE(CWeaponProjectile, CProjectile)

CR_REG_METADATA(CWeaponProjectile,(
	CR_SETFLAG(CF_Synced),
	CR_MEMBER(damages),
	CR_MEMBER(targeted),
	CR_MEMBER(bounced),
	CR_MEMBER(weaponDef),
	CR_MEMBER(target),
	CR_MEMBER(targetPos),
	CR_MEMBER(startPos),
	CR_MEMBER(bounceHitPos),
	CR_MEMBER(bounceParams),
	CR_MEMBER(ttl),
	CR_MEMBER(bounces),
	CR_MEMBER(weaponNum),
	CR_IGNORED(struckShot),
	CR_IGNORED(toldCause),
	CR_IGNORED(endCause),

	CR_POSTLOAD(PostLoad)
))


CWeaponProjectile::CWeaponProjectile(const ProjectileParams& params)
	: CProjectile(params.pos, params.speed, params.owner, true, true, false, false)

	, damages(nullptr)
	, weaponDef(params.weaponDef)
	, target(params.target)

	, ttl(params.ttl)
	, bounces(0)

	, targeted(false)
	, bounced(false)

	, startPos(params.pos)
	, targetPos(params.end)
{
	projectileType = WEAPON_BASE_PROJECTILE;

	assert(weaponDef != nullptr);

	animParams1 = weaponDef->visuals.animParams[0];
	animParams2 = weaponDef->visuals.animParams[1];
	animParams3 = weaponDef->visuals.animParams[2];
	animParams4 = weaponDef->visuals.animParams[3];

	if (weaponDef->IsHitScanWeapon()) {
		hitscan = true;
		// the else-case (default) is handled in CProjectile::Init
		//
		// ray projectiles must all set this to false because their collision
		// detection is handled by the weapons firing them, ProjectileHandler
		// will skip any tests for these
		checkCol = false;
		// type has not yet been set by derived ctor's at this point
		// useAirLos = (projectileType != WEAPON_LIGHTNING_PROJECTILE);
		useAirLos = true;

		// NOTE:
		//   {BeamLaser, Lightning}Projectile's do NOT actually move (their
		//   speed is never added to pos) and never alter their speed either
		//   they additionally override our ::Update (so CProjectile::Update
		//   is also never called) which means assigning speed a non-zerovec
		//   value should have no side-effects
		SetPosition(startPos);
		SetVelocityAndSpeed(targetPos - startPos);

		// ProjectileDrawer vis-culls by pos == startPos, but we
		// want to see the beam even if camera is near targetPos
		// --> use full distance for drawRadius
		SetRadiusAndHeight((targetPos - startPos).Length(), 0.0f);
	}

	{
		myrange = weaponDef->range;

		collisionFlags = weaponDef->collisionFlags;
		weaponNum = params.weaponNum;

		alwaysVisible = weaponDef->visuals.alwaysVisible;
		ignoreWater = weaponDef->waterweapon;

		validTextures = {
			false,
			IsValidTexture(weaponDef->visuals.texture1),
			IsValidTexture(weaponDef->visuals.texture2),
			IsValidTexture(weaponDef->visuals.texture3),
			IsValidTexture(weaponDef->visuals.texture4)
		};
		//whether to skip the draw call
		validTextures[0] = validTextures[1] || validTextures[2] || validTextures[3] || validTextures[4];
	}

	{
		CSolidObject* so = nullptr;
		CWeaponProjectile* po = nullptr;

		if ((so = dynamic_cast<CSolidObject*>(target)) != nullptr)
			AddDeathDependence(so, DEPENDENCE_WEAPONTARGET);

		if ((po = dynamic_cast<CWeaponProjectile*>(target)) != nullptr) {
			po->SetBeingIntercepted(po->IsBeingIntercepted() || weaponDef->interceptSolo);
			AddDeathDependence(po, DEPENDENCE_INTERCEPTTARGET);
		}
	}

	if (params.model != nullptr) {
		model = params.model;
	} else {
		model = weaponDef->LoadModel();
	}

	if (params.owner == nullptr) {
		// the else-case (default) is handled in CProjectile::Init
		ownerID = params.ownerID;
		teamID = params.teamID;
		allyteamID = teamHandler.IsValidTeam(teamID)? teamHandler.AllyTeam(teamID): -1;
	}

	if (ownerID != -1u && weaponNum != -1u) {
		const CUnit* owner = unitHandler.GetUnit(ownerID);
		const CWeapon* weapon = (owner != nullptr && weaponNum < owner->weapons.size())? owner->weapons[weaponNum]: nullptr;

		if (weapon != nullptr) {
			damages = DynDamageArray::IncRef(weapon->damages);

			myrange = weapon->range;

			// inherit from weapon instance if possible since Lua can change the flags at runtime
			collisionFlags = weapon->collisionFlags;
		}
	}

	if (damages == nullptr)
		damages = DynDamageArray::IncRef(&weaponDef->damages);

	if (params.cegID != -1u) {
		cegID = params.cegID;
	} else {
		cegID = weaponDef->ptrailExplosionGeneratorID;
	}

	// KT1 hook: CO14, a bomb is told to the rules in AddProjectile, and the Drop rule sets its fall there so that it lands on its target.
	// Its own fall stands before that: set after it, as CExplosiveProjectile did, it took the bomb's first step
	if (weaponDef->type == "AircraftBomb")
		mygravity = params.gravity;

	// must happen after setting position and velocity
	projectileHandler.AddProjectile(this);
	quadField.AddProjectile(this);

	ASSERT_SYNCED(id);

	if (!weaponDef->targetable)
		return;

	interceptHandler.AddInterceptTarget(this, targetPos);
}


CWeaponProjectile::~CWeaponProjectile()
{
	RECOIL_DETAILED_TRACY_ZONE;
	DynDamageArray::DecRef(damages);
}


void CWeaponProjectile::Explode(
	CUnit* hitUnit,
	CFeature* hitFeature,
	CWeapon* hitWeapon,
	float3 impactPos,
	float3 impactDir
) {
	const DamageArray& stepDamages = damages->GetDynamicDamages(startPos, impactPos);
	const KT1::Core::Projectiles::EndCause cause = KT1::Core::Projectiles::ExplosionCause(toldCause,
		hitUnit != nullptr || hitFeature != nullptr || hitWeapon != nullptr || struckShot != nullptr);
	const auto explode = [&](const DamageArray& damageArray) { helper->Explosion(CExplosionParams{
		.pos                  = impactPos,
		.dir                  = impactDir.SafeNormalize(),
		.damages              = damageArray,
		.weaponDef            = weaponDef,
		.owner                = owner(),
		.hitObject            = ExplosionHitObject(hitUnit, hitFeature, hitWeapon, struckShot, cause),
		.craterAreaOfEffect   = damages->craterAreaOfEffect,
		.damageAreaOfEffect   = damages->damageAreaOfEffect,
		.edgeEffectiveness    = damages->edgeEffectiveness,
		.explosionSpeed       = damages->explosionSpeed,
		.gfxMod               = weaponDef->noExplode ? 0.3f : 1.0f,
		.maxGroundDeformation = 0.0f,
		.impactOnly           = weaponDef->impactOnly,
		.ignoreOwner          = weaponDef->noExplode || weaponDef->noSelfDamage,
		.damageGround         = true,
		.projectileID         = static_cast<uint32_t>(id)
	}); };

	// a shot that goes on through what it hits does so in every step: the same damage a second
	if (weaponDef->noExplode && StockSteps::Repeats(GAME_SPEED) > 1)
		explode(stepDamages * PerStep::Speed(1.0f, GAME_SPEED));
	else
		explode(stepDamages);

	if (weaponDef->noExplode && !TraveledRange())
		return;

	// remove ourselves from the simulation (otherwise
	// keep traveling and generating more explosions)
	endCause = cause;
	CProjectile::Collision();
}

void CWeaponProjectile::Collision()
{
	RECOIL_DETAILED_TRACY_ZONE;

	float3 impactPos = pos;
	float3 impactDir = speed;
	if (hitscan) {
		impactPos = targetPos;
		impactDir = targetPos - startPos;
	};

	if (weaponDef->customParams.find("retarget_on_miss") != weaponDef->customParams.end()) {   // port 06-063
		// KT1 hook: pr-combat-03, a shot that meets another projectile is no miss
		const bool stopped = struckShot != nullptr || toldCause == KT1::Core::Projectiles::EndCause::ShotDown;
		SupComTargeting::ShotLanded(GetOwnerID(), weaponNum, stopped ? KT1::Core::Targeting::SHOT_STOPPED : KT1::Core::Targeting::SHOT_ON_NOTHING, gs->frameNum);
	}
	Explode(nullptr, nullptr, nullptr, impactPos, impactDir);
}

void CWeaponProjectile::CollideWithShot(CWeaponProjectile* shot)
{
	struckShot = shot;
	Collision();
	struckShot = nullptr;
}

void CWeaponProjectile::CollideWithSurface()
{
	toldCause = KT1::Core::Projectiles::EndCause::Surface;
	Collision();
	toldCause = KT1::Core::Projectiles::EndCause::Unknown;
}

void CWeaponProjectile::CollideShotDown(CWeapon* by)
{
	toldCause = KT1::Core::Projectiles::EndCause::ShotDown;
	if (by != nullptr)
		Collision(by);
	else
		Collision();
	toldCause = KT1::Core::Projectiles::EndCause::Unknown;
}

void CWeaponProjectile::TellStopped() const
{
	if (weaponDef->customParams.find("retarget_on_miss") != weaponDef->customParams.end())
		SupComTargeting::ShotLanded(GetOwnerID(), weaponNum, KT1::Core::Targeting::SHOT_STOPPED, gs->frameNum);
}

void CWeaponProjectile::DeleteShotDown()
{
	// the standard generator has no layers to pick from
	if (!deleteMe && weaponDef->impactExplosionGeneratorID != CExplosionGeneratorHandler::EXPGEN_ID_STANDARD) {
		float3 endDir = speed;
		explGenHandler.GenExplosion(weaponDef->impactExplosionGeneratorID, pos, endDir.SafeNormalize(),
			damages->GetDynamicDamages(startPos, pos).GetDefault(), damages->damageAreaOfEffect, 1.0f, owner(),
			ExplosionHitObject(KT1::Core::Projectiles::EndCause::Removed));
	}
	endCause = KT1::Core::Projectiles::EndCause::Removed;
	Delete();
}

void CWeaponProjectile::Collision(CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;

	assert(feature);
	float3 impactPos = pos;
	float3 impactDir = speed;

	if (hitscan) {
		impactPos = feature->pos;
		impactDir = targetPos - startPos;
	}

	if (gsRNG.NextFloat() < weaponDef->fireStarter)
		feature->StartFire();

	if (weaponDef->customParams.find("retarget_on_miss") != weaponDef->customParams.end())   // port 06-063
		SupComTargeting::ShotLanded(GetOwnerID(), weaponNum, -1, gs->frameNum);
	Explode(nullptr, feature, nullptr, impactPos, impactDir);
}

void CWeaponProjectile::Collision(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;

	assert(unit);
	float3 impactPos = pos;
	float3 impactDir = speed;

	if (hitscan) {
		impactPos = unit->pos;
		impactDir = targetPos - startPos;
	}

	if (weaponDef->customParams.find("retarget_on_miss") != weaponDef->customParams.end())   // port 06-063
		SupComTargeting::ShotLanded(GetOwnerID(), weaponNum, unit->id, gs->frameNum);
	Explode(unit, nullptr, nullptr, impactPos, impactDir);
}

void CWeaponProjectile::Collision(CWeapon* weapon)
{
	RECOIL_DETAILED_TRACY_ZONE;

	assert(weapon);
	float3 impactPos = pos;
	float3 impactDir = speed;

	if (hitscan) {
		impactPos = weapon->owner ? weapon->owner->pos : pos;
		impactDir = targetPos - startPos;
	}

	// KT1 hook: pr-combat-03, on an engine shield, or shot down by the weapon: no miss
	TellStopped();
	Explode(nullptr, nullptr, weapon, impactPos, impactDir);
}

void CWeaponProjectile::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	CProjectile::Update();
	UpdateGroundBounce();
	UpdateInterception();
}

void CWeaponProjectile::UpdateInterception()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (target == nullptr)
		return;

	CWeaponProjectile* po = dynamic_cast<CWeaponProjectile*>(target);

	if (po == nullptr)
		return;

	// we are the interceptor, point us toward the interceptee pos each frame
	// (normally not needed, subclasses handle it directly in their Update()'s
	// *until* our owner dies)
	if (owner() == nullptr)
		targetPos = po->pos + po->speed;

	static auto GetWeapon = [](const CWeaponProjectile* po) -> CWeapon* {
		const auto* poOwner = po->owner();
		if (!poOwner)
			return nullptr;

		if (po->weaponNum < 0 || po->weaponNum >= poOwner->weapons.size())
			return nullptr;

		return poOwner->weapons[po->weaponNum];
	};

	if (hitscan) {
		// KT1 hook (07-042): the target projectile (no collision extents of its own) is tested
		// against this beam's segment, not a point on the infinite line: its squared distance to
		// the segment within its velocity squared plus the slack (SQUARE_SIZE elmos a map unit).
		// The army/category gates on the target assignment stand; collide_entity off: no hit.
		const auto gateIt = weaponDef->customParams.find("collide_entity");
		const bool collideEntity = gateIt == weaponDef->customParams.end() || (gateIt->second != "0" && gateIt->second != "false");
		if (collideEntity) {
			const float3 seg = targetPos - startPos;
			float frac = 1.0f;
			const float distSq = KT1::Core::Projectiles::SegmentPointDistSq(
				KT1::Core::Projectiles::V3{startPos.x, startPos.y, startPos.z},
				KT1::Core::Projectiles::V3{seg.x, seg.y, seg.z}, seg.Length(),
				KT1::Core::Projectiles::V3{po->pos.x, po->pos.y, po->pos.z}, frac);
			const float slackSq = KT1::Core::Projectiles::HomingSlackSq(static_cast<float>(SQUARE_SIZE));
			if (distSq <= po->speed.SqLength() + slackSq) {
				po->CollideShotDown(GetWeapon(po));
				CollideWithShot(po);
			}
		}
	} else {
		// KT1 hook: a torpedo lured by a depth charge is no interceptor of it: the Defence rule decides that hit
		if (po->weaponDef->customParams.find("depthcharge_lure") != po->weaponDef->customParams.end())
			return;
		// FIXME: if (pos.SqDistance(po->pos) < Square(weaponDef->collisionSize)) {
		float distSq = pos.SqDistance(po->pos);
		for (int i = 1; i < StockSteps::Repeats(GAME_SPEED); ++i) {   // where both were 1/30 s apart on their way here
			const float back = StockSteps::Back(i, GAME_SPEED);
			distSq = std::min(distSq, (pos - speed * back).SqDistance(po->pos - po->speed * back));
		}
		if (distSq < Square(damages->damageAreaOfEffect)) {
			po->CollideShotDown(GetWeapon(po));
			CollideWithShot(po);
		}
	}
}


void CWeaponProjectile::UpdateGroundBounce()
{
	RECOIL_DETAILED_TRACY_ZONE;
	#if 1
	// projectile is not allowed to bounce on either surface
	if (!weaponDef->groundBounce && !weaponDef->waterBounce)
		return;

	// maximum number of bounce already reached?
	if (weaponDef->numBounce != -1 // infinite
	&&  bounces >= weaponDef->numBounce)
		return;

	if (luaMoveCtrl)
		return;
	if (ttl <= 0) {
		// //drop scheduled bounce, so HasScheduledBounce() check inside
		// CProjectileHandler::CheckGroundCollisions(ProjectileContainer& pc) is false
		bounced = false;
		return;
	}
	#endif

	if (!bounced) {
		// projectile has already been updated by ProjectileHandler
		// therefore if we detect a ground or water intersection here, it
		// actually happens after this frame and should schedule a bounce
		// for the next
		const float groundDist = (weaponDef->groundBounce)? CGround::LineGroundCol(pos, pos + speed): -1.0f;
		const float  waterDist = (weaponDef->waterBounce)? CGround::LinePlaneCol(pos, dir, speed.w, CGround::GetWaterLevel(pos.x, pos.z)): -1.0f;
		const float bounceDist = std::min(mix(groundDist, speed.w * 10000.0f, groundDist < 0.0f), mix(waterDist, speed.w * 10000.0f, waterDist < 0.0f));

		if ((bounced = (bounceDist >= 0.0f && bounceDist <= speed.w))) {
			bounceHitPos = pos + dir * bounceDist;
			bounceParams = {bounceDist, speed.w, std::min(1.0f, bounceDist / speed.w)};
		}

		return;
	}

	{
		// FIXME: ignoreWater?
		const float3 bounceNormal = mix(CGround::GetNormal(bounceHitPos.x, bounceHitPos.z), UpVector, (bounceHitPos.y <= 0.0f));

		const float moveDistance = bounceParams.y * (1.0f - bounceParams.z);
		const float  normalSpeed = math::fabs(speed.dot(bounceNormal));

		CWorldObject::SetVelocity(speed - (speed + bounceNormal * normalSpeed) * (1 - weaponDef->bounceSlip   ));
		CWorldObject::SetVelocity(         speed + bounceNormal * normalSpeed  * (1 + weaponDef->bounceRebound));
		SetVelocityAndSpeed(speed);
		// the above changes speed.w so this would be marginally incorrect
		// SetPosition(bounceHitPos + speed * (1.0f - bounceParams.z));
		SetPosition(bounceHitPos + dir * moveDistance);

		explGenHandler.GenExplosion(
			weaponDef->bounceExplosionGeneratorID,
			bounceHitPos,
			bounceNormal,
			speed.w,
			1.0f,
			1.0f,
			owner(),
			ExplosionHitObject()
		);

		bounced = false;
	}

	++bounces;
}


void CWeaponProjectile::DrawOnMinimap() const
{
	RECOIL_DETAILED_TRACY_ZONE;
	AddMiniMapVertices({ pos        , color4::yellow }, { pos + speed, color4::yellow });
}


bool CWeaponProjectile::CanBeInterceptedBy(const WeaponDef* wd) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return ((weaponDef->targetable & wd->interceptor) != 0);
}


void CWeaponProjectile::DependentDied(CObject* o)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (o != target)
		return;

	target = nullptr;
}


void CWeaponProjectile::PostLoad()
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(weaponDef != nullptr);
	model = weaponDef->LoadModel();
}
