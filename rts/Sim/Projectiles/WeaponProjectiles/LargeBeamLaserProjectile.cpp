/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "LargeBeamLaserProjectile.h"
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "Sim/Misc/GlobalConstants.h"
#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/ShotFollower/BeamEnds.h"
#include "Game/KT1/Core/ShotFollower/ShotFollowerCore.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/CommandAI/Command.h"
#include <algorithm>
#include <cstdlib>
#include "System/SpringMath.h"
#include <cstring> //memset

#include "System/Misc/TracyDefs.h"

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;

CR_BIND_DERIVED(CLargeBeamLaserProjectile, CWeaponProjectile, )

CR_REG_METADATA(CLargeBeamLaserProjectile,(
	CR_SETFLAG(CF_Synced),
	CR_MEMBER(coreColStart),
	CR_MEMBER(edgeColStart),
	CR_MEMBER(thickness),
	CR_MEMBER(corethickness),
	CR_MEMBER(flaresize),
	CR_MEMBER(tilelength),
	CR_MEMBER(scrollspeed),
	CR_MEMBER(pulseSpeed),
	CR_MEMBER(decay)
))


CLargeBeamLaserProjectile::CLargeBeamLaserProjectile(const ProjectileParams& params): CWeaponProjectile(params)
	, thickness(0.0f)
	, corethickness(0.0f)
	, flaresize(0.0f)
	, tilelength(0.0f)
	, scrollspeed(0.0f)
	, pulseSpeed(0.0f)
	, decay(1.0f)
{
	projectileType = WEAPON_LARGEBEAMLASER_PROJECTILE;

	if (weaponDef != nullptr) {
		assert(weaponDef->IsHitScanWeapon());

		thickness     = weaponDef->visuals.thickness;
		corethickness = weaponDef->visuals.corethickness;
		flaresize     = weaponDef->visuals.laserflaresize;
		tilelength    = weaponDef->visuals.tilelength;
		scrollspeed   = weaponDef->visuals.scrollspeed;
		pulseSpeed    = weaponDef->visuals.pulseSpeed;
		decay         = weaponDef->visuals.beamdecay;

		coreColStart[0] = (weaponDef->visuals.color2.x * 255);
		coreColStart[1] = (weaponDef->visuals.color2.y * 255);
		coreColStart[2] = (weaponDef->visuals.color2.z * 255);
		coreColStart[3] = 1;
		edgeColStart[0] = (weaponDef->visuals.color.x * 255);
		edgeColStart[1] = (weaponDef->visuals.color.y * 255);
		edgeColStart[2] = (weaponDef->visuals.color.z * 255);
		edgeColStart[3] = 1;
	}
	else {
		memset(&coreColStart[0], 0, sizeof(coreColStart));
		memset(&edgeColStart[0], 0, sizeof(edgeColStart));
	}
}



void CLargeBeamLaserProjectile::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1: keep only the last continuous strip on screen for its release
	// interval. Values above the normal lifetime encode the visual tail in
	// the already serialized TTL. Never repeat impacts, sparks or gameplay.
	const auto delay = weaponDef->customParams.find("beam_off_delay_ticks");
	if (delay != weaponDef->customParams.end()) {
		const CUnit* u = owner();
		const CWeapon* slot = u && weaponNum < u->weapons.size() ? u->weapons[weaponNum] : nullptr;
		if (!slot || slot->weaponDef != weaponDef || u->isDead || u->KT1HeldAboard()) {   // RR-6: a stunned unit's salvo fires on
			deleteMe = true;
			return;
		}
		const int normal = weaponDef->beamLaserTTL;
		const bool released = ttl > normal;
		const bool renewed = slot->nextSalvo - slot->salvoDelay == gs->frameNum;
		if (released) {
			deleteMe = renewed || u->fireState == FIRESTATE_HOLDFIRE || --ttl <= normal;
			return;
		}
		// A strip normally expires just before its refresh. Keep the final
		// visible frame until the refresh can actually replace it, so contact
		// loss between samples still gets a tail. Do not extend a paused slot.
		if (renewed && ttl < normal) {
			deleteMe = true;
			return;
		}
		const auto& target = slot->GetCurrentTarget();
		const bool lost = !slot->HaveTarget() || (slot->HaveUnitTarget() &&
			(target.unit == nullptr || target.unit->isDead || !slot->TestRange(target.unit->aimPos, target)));
		if (ttl == 1 && normal > 1 && !lost && !renewed && slot->reloadStatus > gs->frameNum &&
				slot->reloadStatus - gs->frameNum <= normal && u->fireState != FIRESTATE_HOLDFIRE)
			return;
		if (!renewed && lost && u->fireState != FIRESTATE_HOLDFIRE) {
			const int frames = std::clamp(Rate::Of30(std::atoi(delay->second.c_str()), GAME_SPEED), 0, 10 * GAME_SPEED);
			if (frames > 0) {
				ttl = normal + frames;
				return;
			}
		}
	}
	if ((--ttl) <= 0) {
		deleteMe = true;
	} else {
		for (int i = 0; i < 3; i++) {
			coreColStart[i] = (uint8_t)(coreColStart[i] * decay);
			edgeColStart[i] = (uint8_t)(edgeColStart[i] * decay);
		}

		explGenHandler.GenExplosion(
			cegID,
			startPos + ((targetPos - startPos) / ttl),
			targetPos - startPos,
			0.0f,
			flaresize,
			0.0f,
			owner(),
			ExplosionHitObject()
		);
	}

	UpdateInterception();
}

void CLargeBeamLaserProjectile::Draw()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (deleteMe && ttl > 0) return;
	if (!validTextures[0])
		return;

	{	// KT1: the beam's depth cut-off on its nearer end, scaled by the effects detail option
		const float3& cp = camera->GetPos();
		const float3& fw = camera->GetForward();
		const float cut = KT1::ZoomGates::DetailFactor("effects");
		namespace SF = KT1::Core::ShotFollower;
		if (!SF::BeamIn(SF::ViewDepth(startPos.x, startPos.y, startPos.z, cp.x, cp.y, cp.z, fw.x, fw.y, fw.z, cut),
				SF::ViewDepth(targetPos.x, targetPos.y, targetPos.z, cp.x, cp.y, cp.z, fw.x, fw.y, fw.z, cut), SF::BEAM_CUTOFF_ELMOS))
			return;
	}

	UpdateAnimParams();

	const float3 midPos = (targetPos + startPos) * 0.5f;
	const float3 cameraDir = (midPos - camera->GetPos()).SafeANormalize();
	// beam's coor-system; degenerate if targetPos == startPos
	const float3 zdir = (targetPos - startPos).SafeANormalize();
	const float3 xdir = (cameraDir.cross(zdir)).SafeANormalize();
	const float3 ydir = (cameraDir.cross(xdir));

	float3 pos1 = startPos;
	float3 pos2 = targetPos;

	const float startTex = 1.0f - ((gu->modGameTime * scrollspeed) - int(gu->modGameTime * scrollspeed));
	const float texSizeX = weaponDef->visuals.texture1->xend - weaponDef->visuals.texture1->xstart;

	const float beamEdgeSize = thickness;
	const float beamCoreSize = beamEdgeSize * corethickness;
	const float beamLength   = (targetPos - startPos).dot(zdir);
	const float flareEdgeSize = thickness * flaresize;
	const float flareCoreSize = flareEdgeSize * corethickness;

	const float beamTileMinDst = tilelength * (1.0f - startTex);
	const float beamTileMaxDst = beamLength - tilelength;
	// note: beamTileMaxDst can be negative, in which case we want numBeamTiles to equal zero
	// KT1: rounded up, so the last piece is one tile or less. Rounded to the nearest, it lay over a whole tile and ran past the
	// strip's end in the texture atlas half of the time: it showed its neighbours there, red or white pieces of other beams.
	const int numBeamTiles = static_cast<int>(std::ceil((std::max(beamTileMinDst, beamTileMaxDst) - beamTileMinDst) / tilelength));

	const auto* WT1 = weaponDef->visuals.texture1;
	const auto* WT2 = weaponDef->visuals.texture2;
	const auto* WT3 = weaponDef->visuals.texture3;
	const auto* WT4 = weaponDef->visuals.texture4;

	if (validTextures[1]) {
		// KT1: one piece of the strip, from and to in elmos along the beam, x0 and x1 its place in the texture. The beam's
		// ends come up and go out instead of being cut off square (BeamEnds.h)
		namespace SF = KT1::Core::ShotFollower;
		const SF::BeamEnds ends = SF::EndsOf(beamEdgeSize, beamLength, flaresize > 0.0f);
		const auto piece = [&](float from, float to, float x0, float x1) {
			if (to <= from) return;
			const auto cuts = SF::BeamCuts(from, to, beamLength, ends);
			for (size_t c = 0; c + 1 < cuts.size(); ++c) {
				if (cuts[c + 1] <= cuts[c]) continue;
				const float3 a = startPos + zdir * cuts[c], b = startPos + zdir * cuts[c + 1];
				const float xa = x0 + (x1 - x0) * (cuts[c] - from) / (to - from), xb = x0 + (x1 - x0) * (cuts[c + 1] - from) / (to - from);
				const float la = SF::BeamBright(cuts[c], beamLength, ends), lb = SF::BeamBright(cuts[c + 1], beamLength, ends);
				const auto strip = [&](float size, const uint8_t* colour) {
					uint8_t ca[4], cb[4];
					for (int i = 0; i < 4; i++) {
						ca[i] = i < 3 ? static_cast<uint8_t>(static_cast<int>(colour[i] * la)) : colour[i];
						cb[i] = i < 3 ? static_cast<uint8_t>(static_cast<int>(colour[i] * lb)) : colour[i];
					}
					AddEffectsQuad<1>(
						WT1->pageNum,
						{ a - (xdir * size), xa, WT1->ystart, ca },
						{ b - (xdir * size), xb, WT1->ystart, cb },
						{ b + (xdir * size), xb, WT1->yend  , cb },
						{ a + (xdir * size), xa, WT1->yend  , ca }
					);
				};
				strip(beamEdgeSize, &edgeColStart[0]);
				strip(beamCoreSize, &coreColStart[0]);
			}
		};
		const float firstTex = WT1->xstart + startTex * texSizeX;

		if (beamTileMinDst > beamLength) {
			// beam short enough to be drawn by one polygon
			piece(0.0f, beamLength, firstTex, firstTex + (beamLength / tilelength) * texSizeX);   // KT1: its true share of the strip, not all that is left of it
		} else {
			// beam longer than one polygon: its start, whole tiles, its end
			piece(0.0f, beamTileMinDst, firstTex, WT1->xend);
			for (int n = 0; n < numBeamTiles; ++n)
				piece(beamTileMinDst + n * tilelength, beamTileMinDst + (n + 1) * tilelength, WT1->xstart, WT1->xend);
			const float last = beamTileMinDst + numBeamTiles * tilelength;
			piece(last, beamLength, WT1->xstart, WT1->xstart + ((beamLength - last) / tilelength) * texSizeX);
		}
	}

	if (validTextures[2]) {
		AddEffectsQuad<2>(
			WT2->pageNum,
			{ pos2 - (xdir * beamEdgeSize),                         WT2->xstart, WT2->ystart, edgeColStart },
			{ pos2 - (xdir * beamEdgeSize) + (ydir * beamEdgeSize), WT2->xend,   WT2->ystart, edgeColStart },
			{ pos2 + (xdir * beamEdgeSize) + (ydir * beamEdgeSize), WT2->xend,   WT2->yend,   edgeColStart },
			{ pos2 + (xdir * beamEdgeSize),                         WT2->xstart, WT2->yend,   edgeColStart }
		);

		AddEffectsQuad<2>(
			WT2->pageNum,
			{ pos2 - (xdir * beamCoreSize),                         WT2->xstart, WT2->ystart, coreColStart },
			{ pos2 - (xdir * beamCoreSize) + (ydir * beamCoreSize), WT2->xend,   WT2->ystart, coreColStart },
			{ pos2 + (xdir * beamCoreSize) + (ydir * beamCoreSize), WT2->xend,   WT2->yend,   coreColStart },
			{ pos2 + (xdir * beamCoreSize),                         WT2->xstart, WT2->yend,   coreColStart }
		);
	}

	float pulseStartTime = (gu->modGameTime * pulseSpeed) - int(gu->modGameTime * pulseSpeed);
	float muzzleEdgeSize = thickness * flaresize * pulseStartTime;
	float muzzleCoreSize = muzzleEdgeSize * 0.6f;

	uint8_t coreColor[4] = { 0, 0, 0, 1 };
	uint8_t edgeColor[4] = { 0, 0, 0, 1 };

	for (int i = 0; i < 3; i++) {
		coreColor[i] = int(coreColStart[i] * (1.0f - pulseStartTime));
		edgeColor[i] = int(edgeColStart[i] * (1.0f - pulseStartTime));
	}

	if (validTextures[3]) {
		// draw muzzleflare
		pos1 = startPos - zdir * (thickness * flaresize) * 0.02f;

		AddEffectsQuad<3>(
			WT3->pageNum,
			{ pos1 + (ydir * muzzleEdgeSize),                           WT3->xstart, WT3->ystart, edgeColor },
			{ pos1 + (ydir * muzzleEdgeSize) + (zdir * muzzleEdgeSize), WT3->xend,   WT3->ystart, edgeColor },
			{ pos1 - (ydir * muzzleEdgeSize) + (zdir * muzzleEdgeSize), WT3->xend,   WT3->yend,   edgeColor },
			{ pos1 - (ydir * muzzleEdgeSize),                           WT3->xstart, WT3->yend,   edgeColor }
		);

		AddEffectsQuad<3>(
			WT3->pageNum,
			{ pos1 + (ydir * muzzleCoreSize),                           WT3->xstart, WT3->ystart, coreColor },
			{ pos1 + (ydir * muzzleCoreSize) + (zdir * muzzleCoreSize), WT3->xend,   WT3->ystart, coreColor },
			{ pos1 - (ydir * muzzleCoreSize) + (zdir * muzzleCoreSize), WT3->xend,   WT3->yend,   coreColor },
			{ pos1 - (ydir * muzzleCoreSize),                           WT3->xstart, WT3->yend,   coreColor }
		);

		pulseStartTime += 0.5f;
		pulseStartTime -= (1.0f * (pulseStartTime > 1.0f));


		for (int i = 0; i < 3; i++) {
			coreColor[i] = int(coreColStart[i] * (1.0f - pulseStartTime));
			edgeColor[i] = int(edgeColStart[i] * (1.0f - pulseStartTime));
		}

		muzzleEdgeSize = thickness * flaresize * pulseStartTime;

		AddEffectsQuad<3>(
			WT3->pageNum,
			{ pos1 + (ydir * muzzleEdgeSize),                           WT3->xstart, WT3->ystart, edgeColor },
			{ pos1 + (ydir * muzzleEdgeSize) + (zdir * muzzleEdgeSize), WT3->xend,   WT3->ystart, edgeColor },
			{ pos1 - (ydir * muzzleEdgeSize) + (zdir * muzzleEdgeSize), WT3->xend,   WT3->yend,   edgeColor },
			{ pos1 - (ydir * muzzleEdgeSize),                           WT3->xstart, WT3->yend,   edgeColor }
		);

		muzzleCoreSize = muzzleEdgeSize * 0.6f;

		AddEffectsQuad<3>(
			WT3->pageNum,
			{ pos1 + (ydir * muzzleCoreSize),                           WT3->xstart, WT3->ystart, coreColor },
			{ pos1 + (ydir * muzzleCoreSize) + (zdir * muzzleCoreSize), WT3->xend,   WT3->ystart, coreColor },
			{ pos1 - (ydir * muzzleCoreSize) + (zdir * muzzleCoreSize), WT3->xend,   WT3->yend,   coreColor },
			{ pos1 - (ydir * muzzleCoreSize),                           WT3->xstart, WT3->yend,   coreColor }
		);
	}

	if (validTextures[4]) {
		// draw flare (moved slightly along the camera direction)
		pos1 = startPos - (camera->GetDir() * 3.0f);

		AddEffectsQuad<4>(
			WT4->pageNum,
			{ pos1 - (camera->GetRight() * flareEdgeSize) - (camera->GetUp() * flareEdgeSize), WT4->xstart, WT4->ystart, edgeColStart },
			{ pos1 + (camera->GetRight() * flareEdgeSize) - (camera->GetUp() * flareEdgeSize), WT4->xend  , WT4->ystart, edgeColStart },
			{ pos1 + (camera->GetRight() * flareEdgeSize) + (camera->GetUp() * flareEdgeSize), WT4->xend  , WT4->yend  , edgeColStart },
			{ pos1 - (camera->GetRight() * flareEdgeSize) + (camera->GetUp() * flareEdgeSize), WT4->xstart, WT4->yend  , edgeColStart }
		);

		AddEffectsQuad<4>(
			WT4->pageNum,
			{ pos1 - (camera->GetRight() * flareCoreSize) - (camera->GetUp() * flareCoreSize), WT4->xstart, WT4->ystart, coreColStart },
			{ pos1 + (camera->GetRight() * flareCoreSize) - (camera->GetUp() * flareCoreSize), WT4->xend  , WT4->ystart, coreColStart },
			{ pos1 + (camera->GetRight() * flareCoreSize) + (camera->GetUp() * flareCoreSize), WT4->xend  , WT4->yend  , coreColStart },
			{ pos1 - (camera->GetRight() * flareCoreSize) + (camera->GetUp() * flareCoreSize), WT4->xstart, WT4->yend  , coreColStart }
		);
	}
}

void CLargeBeamLaserProjectile::DrawOnMinimap() const
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (deleteMe && ttl > 0) return;
	const SColor color = { edgeColStart[0], edgeColStart[1], edgeColStart[2], 255u };

	AddMiniMapVertices({ startPos,  color }, { targetPos, color });
}

int CLargeBeamLaserProjectile::GetProjectilesCount() const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return 32; // too lazy to compute the correct one ...
}