/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "BombDropper.h"
#include <algorithm>
#include <cstdlib>
#include "Game/KT1/Core/Projectiles/StockSteps.h" // KT1 hook: SIM-10HZ, numbers set at 30 steps a second
#include "Game/KT1/Core/Projectiles/TorpedoLife.h" // KT1 hook: CO12 AirTorpedoInReach
#include "Sim/Misc/GlobalConstants.h"
#include "SupComBombRelease.h"
#include "Sim/MoveTypes/SupComAirMoveType.h" // supcom: BombAim
#include "WeaponDef.h"
#include "Game/GameHelper.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Map/MapInfo.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"
#include "System/Log/ILog.h"

#include "System/Misc/TracyDefs.h"

// KT1 hook: SIM-10HZ, the numbers below were set at 30 steps a second and keep their time at another rate
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;


CR_BIND_DERIVED(CBombDropper, CWeapon, )

CR_REG_METADATA(CBombDropper,(
	CR_MEMBER(dropTorpedoes),
	CR_MEMBER(torpMoveRange),
	CR_MEMBER(tracking)
))

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CBombDropper::CBombDropper(CUnit* owner, const WeaponDef* def, bool useTorps)
	: CWeapon(owner, def)
	, dropTorpedoes(useTorps)
{
	// null happens when loading
	if (def != nullptr) {
		torpMoveRange = def->range * useTorps;
		tracking = def->turnrate * def->tracks;
	}

	onlyForward = true;
	doTargetGroundPos = true;
	noAutoTarget = true;
	maxForwardAngleDif = -1.0f;
}


float CBombDropper::GetPredictedImpactTime(const float3& impactPos) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (weaponMuzzlePos.y <= impactPos.y)
		return 0.0f;

	// Definitions:
	// d := (mostly negative) distance from plane to explosion position
	// v := vertical plane speed (bomb starts with it)
	// g := myGravity (negative)
	//
	// We want to solve:    d = v * t + 0.5 * g * t^2
	//                  <=> 0 = t^2 + (2v/g) * t - (2d/g)
	//                             -> a=2v/g    b=-(2d/g)
	// Using pq-formula there are 2 solutions (we want the t>0 +solution):
	//                 x(+,-) = -p +- sqrt((p^2 - q)  with p=a/2   q=b
	//             =>         = -v/g + sqrt(v^2/g^2 + 2d/g)
	//            <=>         = -v/g + sqrt( (v^2 + 2dg)/g^2 )
	//            <=>         = -v/g + sqrt(v^2 + 2dg) / |g|
	// Now we use (g is negative!):  +1/|g| = +1/(-g) = -1/g
	//             =>         = (-v - sqrt(v^2 + 2dg)) / g
	//            <=>         = -(v + sqrt(v^2 + 2dg)) / g

	const float d = impactPos.y - weaponMuzzlePos.y;
	const float v = owner->speed.y;
	const float g = (weaponDef->myGravity == 0) ? mapInfo->map.gravity: -weaponDef->myGravity;

	const float tt = v*v + 2.f * d * g;

	return ((tt >= 0.0f)? ((-v - math::sqrt(tt)) / g) : 0.0f);
}


bool CBombDropper::TestTarget(const float3& pos, const SWeaponTarget& trg) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// assume we can still drop bombs on *partially* submerged targets
	if (!dropTorpedoes && TargetUnderWater(pos, trg))
		return false;
	// assume we can drop torpedoes on any partially or fully submerged target
	if (dropTorpedoes && !TargetInWater(pos, trg))
		return false;

	return CWeapon::TestTarget(pos, trg);
}

bool CBombDropper::TestRange(const float3& tgtPos, const SWeaponTarget& trg) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// bombs always fall down
	if (aimFromPos.y < tgtPos.y)
		return false;

	// KT1 hook: CO12
	if (dropTorpedoes) {
		const auto num = [this](const char* key, float other) {
			const auto it = weaponDef->customParams.find(key);
			return (it != weaponDef->customParams.end())? static_cast<float>(std::atof(it->second.c_str())): other;
		};
		const float3 to = tgtPos - owner->pos;
		const float arc = std::clamp(num("heading_arc_range", 180.0f), 0.0f, 180.0f);   // none stated: any side (UAA0310_unit.bp)
		return KT1::Core::Projectiles::AirTorpedoInReach(to.x, to.z, owner->frontdir.x, owner->frontdir.z,
			range, num("range_min", 0.0f) * SQUARE_SIZE, math::cos(arc * math::DEG_TO_RAD));
	}

	const float fallTime = GetPredictedImpactTime(tgtPos);
	const float dropDist = std::max(1, salvoSize - 1) * salvoDelay * owner->speed.Length2D() * 0.5f;

	// supcom: a bomber's bomb goes for the place its attack run aims at, ahead of a moving unit
	const float3 aimPos = CSupComAirMoveType::BombAim(owner, (trg.type == Target_Unit)? trg.unit: nullptr, tgtPos);

	if (const float th = SupComBombRelease::Threshold(weaponDef); th > 0.0f) {
		const float g = (weaponDef->myGravity == 0) ? -mapInfo->map.gravity : weaponDef->myGravity;
		return SupComBombRelease::OriginalRelease(owner, aimPos, g, th);
	}

	// SupCom: release when the predicted impact point reaches the target (customParams supcom_bomb_impact)
	if (SupComBombRelease::Enabled(weaponDef))
		return SupComBombRelease::InRange(owner, weaponMuzzlePos, aimPos, fallTime, dropDist);

	return (tgtPos.SqDistance2D(aimFromPos + owner->speed * fallTime) < Square(dropDist));
}


bool CBombDropper::CanFire(bool ignoreAngleGood, bool ignoreTargetType, bool ignoreRequestedDir) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return CWeapon::CanFire(true, ignoreTargetType, true);
}


void CBombDropper::FireImpl(const bool scriptCall)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float predict = GetPredictedImpactTime(currentTargetPos);

	if (dropTorpedoes) {
		float3 launchSpeed = owner->speed;

		// if owner is a hovering aircraft, use a fixed launching speed [?? WTF]
		if (owner->unitDef->IsHoveringAirUnit()) {
			launchSpeed = wantedDir * PerStep::Speed(5.0f, GAME_SPEED);
		}

		ProjectileParams params = GetProjectileParams();
		params.pos = weaponMuzzlePos;
		params.end = currentTargetPos;
		params.speed = launchSpeed;
		params.ttl = (ttl == 0) ? ((range / projectileSpeed) + Rate::Of30(15, GAME_SPEED) + predict) : ttl;
		params.tracking = tracking;

		assert(weaponDef->projectileType == WEAPON_TORPEDO_PROJECTILE);
		WeaponProjectileFactory::LoadProjectile(params);
	} else {
		// fudge a bit better lateral aim to compensate for imprecise aircraft steering
		// supcom: the same place as in TestRange
		const float3 aimPos = CSupComAirMoveType::BombAim(owner, (currentTarget.type == Target_Unit)? currentTarget.unit: nullptr, currentTargetPos);
		// KT1 hook: CO14 a bomb with the original's release rule is aimed anew as it leaves, with no spray or sideways help of ours
		const bool originalRule = (SupComBombRelease::Threshold(weaponDef) > 0.0f);
		float3 dif = (aimPos - weaponMuzzlePos) * XZVector;
		float3 dir = owner->speed;

		dir = dir.SafeNormalize();
		// add a random spray
		dir += (gsRNG.NextVector() * SprayAngleExperience() + SalvoErrorExperience());
		dir.y = std::min(0.0f, dir.y);
		dir = dir.SafeNormalize();

		dif -= (dir * dif.dot(dir));
		dif /= std::max(0.01f, predict);

		constexpr float MOST = PerStep::Speed(1.0f, GAME_SPEED);
		if (dif.SqLength() > MOST * MOST) {
			dif /= (dif.Length() / MOST);
		}

		ProjectileParams params = GetProjectileParams();
		params.pos = weaponMuzzlePos;
		params.end = aimPos;
		params.speed = originalRule? SupComBombRelease::LaunchVelocity(owner, weaponDef, HaveTarget()? &aimPos: nullptr): (owner->speed + dif);
		params.ttl = Rate::Of30(1000, GAME_SPEED);
		params.gravity = (weaponDef->myGravity == 0)? mapInfo->map.gravity: -weaponDef->myGravity;

		assert(weaponDef->projectileType == WEAPON_EXPLOSIVE_PROJECTILE);
		WeaponProjectileFactory::LoadProjectile(params);
	}
}

