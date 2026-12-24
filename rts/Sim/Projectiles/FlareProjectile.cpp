/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "FlareProjectile.h"
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "Sim/Misc/GlobalConstants.h"
#include "Game/Camera.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Env/Particles/ProjectileDrawer.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Rendering/Textures/TextureAtlas.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Projectiles/WeaponProjectiles/MissileProjectile.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/Unit.h"

#include "System/Misc/TracyDefs.h"

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;

CR_BIND_DERIVED(CFlareProjectile, CProjectile, )

CR_REG_METADATA(CFlareProjectile, (
	CR_SETFLAG(CF_Synced),
	CR_MEMBER(activateFrame),
	CR_MEMBER(deathFrame),

	CR_MEMBER(numSubProjs),
	CR_MEMBER(maxSubProjs),
	CR_MEMBER(lastSubProj),
	CR_MEMBER(subProjPos),
	CR_MEMBER(subProjVel),
	CR_MEMBER(alphaFalloff)
))

CFlareProjectile::CFlareProjectile(const float3& pos, const float3& speed, CUnit* owner, int activateFrame):
	// these are synced, but neither weapon nor piece
	// (only created by units that can drop flares)
	CProjectile(pos, speed, owner, true, false, false),

	activateFrame(activateFrame),
	deathFrame(activateFrame + ((owner != nullptr)? owner->unitDef->flareTime: 1)),

	numSubProjs(0),
	maxSubProjs(std::min((owner != nullptr)? owner->unitDef->flareSalvoSize: 0, int(std::tuple_size_v<decltype(subProjPos)>))),
	lastSubProj(0)
{
	alphaFalloff = (owner != nullptr)? 1.0f / owner->unitDef->flareTime: 1.0f;
	checkCol = false;
	useAirLos = true;

	SetRadiusAndHeight(45.0f, 0.0f);

	// flares fall slower
	mygravity *= 0.3f;
}


void CFlareProjectile::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const CUnit* owner = CProjectile::owner();
	const UnitDef* ownerDef = (owner != nullptr)? owner->unitDef: nullptr;

	if (gs->frameNum == activateFrame) {
		if (owner != nullptr) {
			SetPosition(owner->pos);
			CWorldObject::SetVelocity(owner->speed);
			CWorldObject::SetVelocity(speed + (owner->rightdir * PerStep::Speed(ownerDef->flareDropVector.x, GAME_SPEED)));
			CWorldObject::SetVelocity(speed + (owner->updir    * PerStep::Speed(ownerDef->flareDropVector.y, GAME_SPEED)));
			CWorldObject::SetVelocity(speed + (owner->frontdir * PerStep::Speed(ownerDef->flareDropVector.z, GAME_SPEED)));
			SetVelocityAndSpeed(speed);
		} else {
			deleteMe = true;
		}
	}
	if (gs->frameNum >= activateFrame) {
		SetPosition(pos + speed);
		SetVelocityAndSpeed((speed * PerStep::Keep(0.95f, GAME_SPEED)) + (UpVector * mygravity));

		//FIXME: just spawn new flares, if new missiles incoming?
		if (owner != nullptr && lastSubProj < (gs->frameNum - ownerDef->flareSalvoDelay) && numSubProjs < maxSubProjs) {
			subProjPos[numSubProjs] = owner->pos;
			subProjVel[numSubProjs] = owner->speed;

			subProjVel[numSubProjs] += (owner->rightdir * PerStep::Speed(ownerDef->flareDropVector.x, GAME_SPEED));
			subProjVel[numSubProjs] += (owner->updir    * PerStep::Speed(ownerDef->flareDropVector.y, GAME_SPEED));
			subProjVel[numSubProjs] += (owner->frontdir * PerStep::Speed(ownerDef->flareDropVector.z, GAME_SPEED));

			numSubProjs += 1;
			lastSubProj = gs->frameNum;

			// try to trick at least one missile into retargeting us
			// (this means flares can steal missiles from each other)
			for (CMissileProjectile* missile: owner->incomingMissiles) {
				if (missile == nullptr)
					continue;

				if (gsRNG.NextFloat() >= ownerDef->flareEfficiency)
					continue;

				missile->SetTargetObject(this);
				missile->AddDeathDependence(this, DEPENDENCE_DECOYTARGET);
			}
		}

		for (int a = 0; a < numSubProjs; ++a) {
			subProjPos[a] += subProjVel[a];
			subProjVel[a] *= PerStep::Keep(0.95f, GAME_SPEED);
			subProjVel[a].y += mygravity;
		}
	}

	deleteMe |= (gs->frameNum >= deathFrame);
}

void CFlareProjectile::Draw()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (gs->frameNum <= activateFrame)
		return;

	constexpr float rad = 6.0f;
	const     float alpha = std::max(0.0f, 1.0f - (gs->frameNum - activateFrame) * alphaFalloff);

	unsigned char col[4];
	col[0] = (unsigned char) (alpha * 1.0f) * 255;
	col[1] = (unsigned char) (alpha * 0.5f) * 255;
	col[2] = (unsigned char) (alpha * 0.2f) * 255;
	col[3] = 1;

	//! CAUTION: loop count must match EnlargeArrays above
	for (int a = 0; a < numSubProjs; ++a) {
		const float3 interPos = subProjPos[a] + subProjVel[a] * globalRendering->timeOffset;

		const auto* fpt = projectileDrawer->flareprojectiletex;
		AddEffectsQuad<0>(
			fpt->pageNum,
			{ interPos - camera->GetRight() * rad - camera->GetUp() * rad, fpt->xstart, fpt->ystart, col },
			{ interPos + camera->GetRight() * rad - camera->GetUp() * rad, fpt->xend,   fpt->ystart, col },
			{ interPos + camera->GetRight() * rad + camera->GetUp() * rad, fpt->xend,   fpt->yend,   col },
			{ interPos - camera->GetRight() * rad + camera->GetUp() * rad, fpt->xstart, fpt->yend,   col }
		);
	}
}

