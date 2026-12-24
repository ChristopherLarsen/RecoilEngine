/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "TorpedoProjectile.h"
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "Sim/Misc/GlobalConstants.h"
#include "Game/Camera.h"
#include "Game/GameHelper.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/ShotFollower/TorpedoWake.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Projectiles/ProjectilesApi.h"
#include "Map/Ground.h"
#include "Rendering/Env/Particles/ProjectileDrawer.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Rendering/Env/Particles/Classes/BubbleProjectile.h"
#include "Rendering/Env/Particles/Classes/SmokeTrailProjectile.h"
#include "Rendering/Textures/TextureAtlas.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/ProjectileMemPool.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringMath.h"
#include "Game/KT1/Core/Projectiles/WaterEntryRamp.h"
#include "Game/KT1/Core/Projectiles/TorpedoLife.h"

#include "System/Misc/TracyDefs.h"

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;

CR_BIND_DERIVED(CTorpedoProjectile, CWeaponProjectile, )

CR_REG_METADATA(CTorpedoProjectile,(
	CR_SETFLAG(CF_Synced),
	CR_MEMBER(ignoreError),
	CR_MEMBER(tracking),
	CR_MEMBER(maxSpeed),
	CR_MEMBER(nextBubble),
	CR_MEMBER(waterSteps),
	CR_MEMBER(startedAbove),
	CR_MEMBER(texx),
	CR_MEMBER(texy)
))


CTorpedoProjectile::CTorpedoProjectile(const ProjectileParams& params): CWeaponProjectile(params)
	, ignoreError(false)

	, tracking(0.0f)
	, maxSpeed(0.0f)

	, nextBubble(4)
	, waterSteps(-1)
	, startedAbove(false)
	, texx(0.0f)
	, texy(0.0f)
{
	projectileType = WEAPON_TORPEDO_PROJECTILE;

	tracking = params.tracking;
	startedAbove = (pos.y > 0.0f);

	if (weaponDef != nullptr)
		maxSpeed = weaponDef->projectilespeed;

	drawRadius = maxSpeed * 8.0f;

	texx = projectileDrawer->torpedotex->xstart - (projectileDrawer->torpedotex->xend - projectileDrawer->torpedotex->xstart) * 0.5f;
	texy = projectileDrawer->torpedotex->ystart - (projectileDrawer->torpedotex->yend - projectileDrawer->torpedotex->ystart) * 0.5f;
}



float3 CTorpedoProjectile::UpdateTargetingPos()
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 targetVel;

	if (target != nullptr) {
		const CSolidObject* to = dynamic_cast<const CSolidObject*>(target);
		const CWeaponProjectile* tp = nullptr;
		const CUnit* tu = nullptr;

		if (to != nullptr) {
			targetPos = to->aimPos;
			targetVel = to->speed;

			if (allyteamID != -1 && !ignoreError) {
				if ((tu = dynamic_cast<const CUnit*>(to)) != nullptr)
					targetPos = tu->GetErrorPos(allyteamID, true);
			}
		} else {
			targetPos = target->pos;

			if ((tp = dynamic_cast<const CWeaponProjectile*>(target)) != nullptr)
				targetVel = tp->speed;

		}
	}

	// set tp.y to 0 if both are false, otherwise no change
	targetPos.y *= (weaponDef->submissile || targetPos.y <= 0.0f);
	return targetVel;
}

float3 CTorpedoProjectile::UpdateTargetingDir(const float3& targetObjVel)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float3 targetLeadVec = targetObjVel * (pos.distance(targetPos) / maxSpeed) * 0.7f;
	const float3 targetLeadDir = (targetPos + targetLeadVec - pos).Normalize();

	float3 targetDirDif = targetLeadDir - dir;

	if (targetDirDif.Length() < tracking) {
		dir = targetLeadDir;
	} else {
		// <tracking> is the projectile's turn-rate, zero if TorpedoLauncher is non-tracking
		targetDirDif = (targetDirDif - (dir * targetDirDif.dot(dir))).SafeNormalize();
		dir = (dir + (targetDirDif * tracking)).SafeNormalize();
	}

	return (dir * speed.w);
}

void CTorpedoProjectile::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 was = TakeStepStart(); // KT1 mean-move
	// tracking only works when we are underwater
	if (!weaponDef->submissile && pos.y > 0.0f) {
		if (!luaMoveCtrl) {
			// must update dir and speed.w here
			SetVelocityAndSpeed(speed + (UpVector * mygravity));
		}
	} else {
		if (KT1::Core::Projectiles::TorpedoStepOf(--ttl) == KT1::Core::Projectiles::TorpedoStep::Run) {
			if (!luaMoveCtrl) {
				const KT1::Core::Projectiles::WaterEntryRamp ramp{weaponDef->waterEntryRampDelay, weaponDef->waterEntryRampStep};
				if (ramp.On() && startedAbove && waterSteps < 0)
					waterSteps = 0;   // KT1 depth-charge-water-entry: first step in the water
				if (KT1::ProjectilesApi::Slowing(id)) {
					// its rule sets the speed until it has a target again
				} else if (waterSteps >= 0) {
					if (waterSteps == 0)
						was = ZeroVector;   // given, not slowed to
					// the original: velocity 0 at entry, then acceleration 0.5 and 1..6 map units/s^2
					speed.w = ramp.Next(speed.w, waterSteps, maxSpeed, GAME_SPEED);
					waterSteps += (waterSteps < (1 << 20));
				} else {
					speed.w = KT1::Core::Projectiles::TorpedoSpeed(speed.w, KT1::ProjectilesApi::Steers(id), weaponDef->weaponacceleration, maxSpeed); // KT1 hook
				}

				const float3 targetObjVel = UpdateTargetingPos();
				const float3 targetHitVel = UpdateTargetingDir(targetObjVel);

				// do not need to update dir or speed.w here
				CWorldObject::SetVelocity(targetHitVel);
			}

			explGenHandler.GenExplosion(
				cegID,
				pos,
				speed,
				ttl,
				damages->damageAreaOfEffect,
				0.0f,
				owner(),
				ExplosionHitObject()
			);
		} else {
			// KT1 torpedo-ttl-detonate: the original fuzes it where it is when its lifetime ends, not after sinking
			Collision();
			return;
		}
	}

	if (!luaMoveCtrl)
		MoveByMean(was);

	if (pos.y < -2.0f) {
		for (int i = 0; i < StockSteps::Repeats(GAME_SPEED); ++i) {
			if ((--nextBubble) != 0)
				continue;
			nextBubble = 1 + (int) (gsRNG.NextFloat() * 1.5f);

			const float scale = KT1::Core::ShotFollower::TorpedoBubbleScale(KT1::Fx::Active()); // KT1 hook: torpedo wake
			projMemPool.alloc<CBubbleProjectile>(
				owner(),
				pos - speed * StockSteps::Back(i, GAME_SPEED) + guRNG.NextVector(),
				(guRNG.NextVector() * 0.1f + UpVector * 0.2f) * PerStep::Speed(1.0f, GAME_SPEED),
				guRNG.NextFloat() * GAME_SPEED + StockSteps::Life(40.0f, GAME_SPEED),
				(guRNG.NextFloat() * 2.0f + 1.0f) * scale,
				PerStep::Speed(0.01f, GAME_SPEED) * scale,
				guRNG.NextFloat() * 0.3f + 0.3f
			);
		}
	}

	UpdateGroundBounce();
	UpdateInterception();
}



void CTorpedoProjectile::Draw()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// do not draw if a 3D model has been defined for us
	if (model != nullptr)
		return;
	// KT1 hook: a definition hides its shot with a size of next to nothing, as for the other weapon types. The stock hull below is 12 by 4
	// elmos whatever the size, so the Hadean torpedoes, which are only light in the original, flew as black slabs (L22039).
	if (weaponDef != nullptr && weaponDef->size <= 0.011f)
		return;

	//UpdateAnimParams();

	float3 r = dir.cross(UpVector);

	if (r.SqLength() < 0.001f)
		r = RgtVector;

	r.Normalize();
	const float3 u = dir.cross(r);
	const float h = 12;
	const float w = 2;
	const SColor col(60, 60, 100, 255);

	const auto& pageNum = projectileDrawer->torpedotex->pageNum;

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos + (r * w),             texx, texy, col },
		{ drawPos + (u * w),             texx, texy, col },
		{ drawPos + (u * w) + (dir * h), texx, texy, col },
		{ drawPos + (r * w) + (dir * h), texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos + (u * w),             texx, texy, col },
		{ drawPos - (r * w),             texx, texy, col },
		{ drawPos - (r * w) + (dir * h), texx, texy, col },
		{ drawPos + (u * w) + (dir * h), texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos - (r * w),             texx, texy, col },
		{ drawPos - (u * w),             texx, texy, col },
		{ drawPos - (u * w) + (dir * h), texx, texy, col },
		{ drawPos - (r * w) + (dir * h), texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos - (u * w),             texx, texy, col },
		{ drawPos + (r * w),             texx, texy, col },
		{ drawPos + (r * w) + (dir * h), texx, texy, col },
		{ drawPos - (u * w) + (dir * h), texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos + (r * w) + (dir * h), texx, texy, col },
		{ drawPos + (u * w) + (dir * h), texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos + (u * w) + (dir * h), texx, texy, col },
		{ drawPos - (r * w) + (dir * h), texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos - (r * w) + (dir * h), texx, texy, col },
		{ drawPos - (u * w) + (dir * h), texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col }
	);

	AddEffectsQuad<0>(
		pageNum,
		{ drawPos - (u * w) + (dir * h), texx, texy, col },
		{ drawPos + (r * w) + (dir * h), texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col },
		{ drawPos + (dir * h * 1.2f),    texx, texy, col }
	);
}

