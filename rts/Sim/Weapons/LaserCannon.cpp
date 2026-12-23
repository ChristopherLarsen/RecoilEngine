/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LaserCannon.h"
#include "WeaponDef.h"
#include "Game/KT1/Core/Ballistics/Ballistics.h"
#include "Game/KT1/Core/Projectiles/TorpedoLife.h"
#include "Game/KT1/Core/Targeting/RangeGate.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"

#include "System/Misc/TracyDefs.h"

CR_BIND_DERIVED(CLaserCannon, CWeapon, )
CR_REG_METADATA(CLaserCannon, (
	CR_MEMBER(color)
))

CLaserCannon::CLaserCannon(CUnit* owner, const WeaponDef* def): CWeapon(owner, def)
{
	RECOIL_DETAILED_TRACY_ZONE;
	//happens when loading
	if (def != nullptr)
		color = def->visuals.color;
}


void CLaserCannon::UpdateProjectileSpeed(const float val)
{
	RECOIL_DETAILED_TRACY_ZONE;
	projectileSpeed = std::max(0.001f, val); // sanitize
	if (weaponDef->supcomRangeHorizontal) return; // KT1: the range does not hang on the speed
	range = std::max(1.0f, std::floor(val / projectileSpeed)) * projectileSpeed;
}
void CLaserCannon::UpdateRange(const float val)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// round range *DOWN* to integer multiple of projectile speed
	//
	// (val / speed) is the total number of frames the projectile
	// is allowed to do damage to objects, ttl decreases from N-1
	// to 0 and collisions are checked at 0 inclusive
	range = KT1::Core::Targeting::LaserRange(val, projectileSpeed, weaponDef->supcomRangeHorizontal); // KT1: the full range
}


// KT1: a launcher that stands at one pitch sends its shot off at that pitch, the way its muzzle faces
static float3 OnePitchDir(const WeaponDef& def, const float3& barrel, const float3& solution)
{
	using namespace KT1::Core::Ballistics;
	const auto axis = def.customParams.find("launch_axis");
	const auto centre = def.customParams.find("pitch_center"), range = def.customParams.find("pitch_range");
	if (axis == def.customParams.end() || LaunchModeOf(axis->second) != LaunchMode::Barrel) return solution;
	if (range == def.customParams.end() || !OnePitch(centre != def.customParams.end(), std::atof(range->second.c_str()))) return solution;
	const float pitch = std::atof(centre->second.c_str()) * math::DEG_TO_RAD;
	const Vec d = AtPitch(Vec{barrel.x, barrel.y, barrel.z}, math::cos(pitch), math::sin(pitch));
	return float3(d.x, d.y, d.z);
}

void CLaserCannon::FireImpl(const bool scriptCall)
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 dir = currentTargetPos - weaponMuzzlePos;

	const float dist = dir.LengthNormalize();
	const int ttlreq = std::ceil(dist / projectileSpeed);
	const int ttlmax = std::floor(range / projectileSpeed) - 1;

	// [?] StrafeAirMovetype cannot align itself properly, change back when that is fixed
	if (onlyForward && owner->unitDef->IsStrafingAirUnit())
		dir = owner->frontdir;
	// PARITY:BAL-BARREL, as Cannon.cpp: customParams.launch_axis = "barrel" leaves along the muzzle piece as it points now.
	// The original launches every projectile along its muzzle bone (UnitWeapon::CreateProjectile), aimed there or not
	else if (const auto it = weaponDef->customParams.find("launch_axis"); it != weaponDef->customParams.end()) {
		using namespace KT1::Core::Ballistics;
		const Vec a = LaunchAxis(Vec{weaponDir.x, weaponDir.y, weaponDir.z}, Vec{dir.x, dir.y, dir.z}, LaunchModeOf(it->second));
		dir = float3(a.x, a.y, a.z);
	}
	// a launcher that stands at one pitch leaves at it, whatever the lines above chose
	dir = OnePitchDir(*weaponDef, weaponDir, dir);

	dir += (gsRNG.NextVector() * SprayAngleExperience() + SalvoErrorExperience());
	dir.Normalize();

	ProjectileParams params = GetProjectileParams();
	params.pos = weaponMuzzlePos;
	if (weaponDef->supcomRangeHorizontal) params.end = currentTargetPos;   // KT1 hook: CMB-005 ground steering reads this point after launch
	params.speed = dir * projectileSpeed;
	// KT1 horizontal range is a map-plane eligibility check. The accepted
	// endpoint can be farther away in 3D, especially for airborne units.
	// Keep the effect through that endpoint without extending nearer hits.
	params.ttl = (weaponDef->supcomRangeHorizontal && weaponDef->selfExplode)
		? ttlreq
		: mix(std::max(ttlreq, ttlmax), std::min(ttlreq, ttlmax), weaponDef->selfExplode);
	params.ttl = KT1::Core::Projectiles::LaserLife(params.ttl, ttl, weaponDef->selfExplode);   // KT1: the original's own lifetime

	WeaponProjectileFactory::LoadProjectile(params);
}
