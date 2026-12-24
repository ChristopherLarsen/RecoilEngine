/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "BeamLaser.h"
#include "PlasmaRepulser.h"
#include "WeaponDef.h"
#include "Game/GameHelper.h"
#include "Game/KT1/Core/Projectiles/BeamHit.h" // KT1 hook: beam versus projectile (07-077)
#include "Game/KT1/Core/Projectiles/BeamLength.h" // KT1 hook: collision-beam length (07-007)
#include "Game/KT1/Core/Targeting/Blacklist.h" // KT1 hook: how a shot counts as a miss
#include "Game/KT1/Core/Targeting/RangeGate.h"
#include "Game/KT1/Core/UnitScript/Shots.h" // KT1 hook: SIM-10HZ, LiveReload
#include "Game/KT1/Rules/Shields/ShieldsApi.h" // KT1 hook: beams stop at shields (08-058)
#include "Game/TraceRay.h"
#include "Lua/SupComTargeting.h" // KT1 port 07-004: retarget_on_miss beam landing (ShotLanded)
#include "Map/Ground.h"
#include "Sim/Misc/CollisionHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/StrafeAirMoveType.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileFactory.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Matrix44f.h"
#include "System/SpringMath.h"

#include "System/Misc/TracyDefs.h"

#include <cstdlib>
#include <vector>

#define SWEEPFIRE_ENABLED 1

CR_BIND(KT1::Core::Projectiles::BeamCadence, )
CR_REG_METADATA(KT1::Core::Projectiles::BeamCadence, (CR_MEMBER(intervalSteps), CR_MEMBER(counter), CR_MEMBER(enabled)))

CR_BIND_DERIVED(CBeamLaser, CWeapon, )

CR_REG_METADATA(CBeamLaser,(
	CR_MEMBER(color),
	CR_MEMBER(oldDir),

	CR_MEMBER(salvoDamageMult),
	CR_MEMBER(cadence),
	CR_MEMBER(beamOn),
	CR_MEMBER(lastBeamLength),
	CR_MEMBER(collisionTick),
	CR_MEMBER(sweepFireState)
))

CR_BIND(CBeamLaser::SweepFireState, )
CR_REG_METADATA_SUB(CBeamLaser, SweepFireState, (
	CR_MEMBER(sweepInitPos),
	CR_MEMBER(sweepGoalPos),
	CR_MEMBER(sweepInitDir),
	CR_MEMBER(sweepGoalDir),
	CR_MEMBER(sweepCurrDir),
	CR_MEMBER(sweepTempDir),
	CR_MEMBER(sweepInitDst),
	CR_MEMBER(sweepGoalDst),
	CR_MEMBER(sweepCurrDst),
	CR_MEMBER(sweepStartAngle),
	CR_MEMBER(sweepFiring)
))



void CBeamLaser::SweepFireState::Init(const float3& newTargetPos, const float3& muzzlePos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	sweepInitPos = sweepGoalPos;
	sweepInitDst = (sweepInitPos - muzzlePos).Length2D();

	sweepGoalPos = newTargetPos;
	sweepGoalDst = (sweepGoalPos - muzzlePos).Length2D();
	sweepCurrDst = sweepInitDst;

	sweepInitDir = (sweepInitPos - muzzlePos).SafeNormalize();
	sweepGoalDir = (sweepGoalPos - muzzlePos).SafeNormalize();

	sweepStartAngle = math::acosf(std::clamp(sweepInitDir.dot(sweepGoalDir), -1.0f, 1.0f));
	sweepFiring = true;
}

float CBeamLaser::SweepFireState::GetTargetDist2D() const {
	RECOIL_DETAILED_TRACY_ZONE;
	if (sweepStartAngle < 0.01f)
		return sweepGoalDst;

	const float sweepCurAngleCos = sweepCurrDir.dot(sweepGoalDir);
	const float sweepCurAngleRad = math::acosf(std::clamp(sweepCurAngleCos, -1.0f, 1.0f));

	// goes from 1 to 0 as the angular difference decreases during the sweep
	const float sweepAngleAlpha = (std::clamp(sweepCurAngleRad / sweepStartAngle, 0.0f, 1.0f));

	// get the linearly-interpolated beam length for this point of the sweep
	return (mix(sweepInitDst, sweepGoalDst, 1.0f - sweepAngleAlpha));
}



CBeamLaser::CBeamLaser(CUnit* owner, const WeaponDef* def)
	: CWeapon(owner, def)
	, salvoDamageMult(1.0f)
	, lastBeamLength(0.0f)
	, collisionTick(-1) // no collision check yet; the first opted-in shot preloads it to the interval (07-007)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// null happens when loading
	if (def != nullptr)
		color = def->visuals.color;

	sweepFireState.SetDamageAllies((collisionFlags & Collision::NOFRIENDLIES) == 0);
}



void CBeamLaser::Init()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!weaponDef->beamburst) {
		salvoDelay = 0;
		salvoSize = int(weaponDef->beamtime * GAME_SPEED);
		salvoSize = std::max(salvoSize, 1);

		// multiply damage with this on each shot so the total damage done is correct
		salvoDamageMult = 1.0f / salvoSize;

		// KT1 port 07-004 (CMB-013): customParams beam_interval (a delay in seconds) puts this beam on a
		// collision cadence; each due shot deals full damage (CMB-013 R1), so damage per second is
		// damage / beam_interval. No beam_interval means no cadence (intervalSteps stays < 0). Beamburst keeps cadence off.
		if (const auto it = weaponDef->customParams.find("beam_interval"); it != weaponDef->customParams.end()) {
			cadence.intervalSteps = KT1::Core::Projectiles::BeamIntervalSteps((float)std::atof(it->second.c_str()));
			salvoDamageMult = 1.0f; // CMB-013 R1: each due hit deals full wpn.damage once per beam_interval
		}
	}

	CWeapon::Init();

	muzzleFlareSize = 0.0f;
}

void CBeamLaser::UpdatePosAndMuzzlePos()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (sweepFireState.IsSweepFiring()) {
		const int weaponPiece = owner->script->QueryWeapon(weaponNum);
		const auto weaponMat = owner->script->GetPieceMatrix(weaponPiece);

		const float3 relWeaponPos = weaponMat.GetPos();
		const float3 newWeaponDir = owner->GetObjectSpaceVec(float3(weaponMat[2], weaponMat[6], weaponMat[10]));

		relWeaponMuzzlePos = owner->script->GetPiecePos(weaponPiece);
		if (owner->unitDef->kt1MuzzleScale != 1.0f)
			relWeaponMuzzlePos *= owner->unitDef->kt1MuzzleScale; // KT1 hook: drawn Commander size

		aimFromPos = owner->GetObjectSpacePos(relWeaponPos * float3(-1.0f, 1.0f, -1.0f)); // ??
		weaponMuzzlePos = owner->GetObjectSpacePos(relWeaponMuzzlePos);

		sweepFireState.SetSweepTempDir(newWeaponDir);
	} else {
		// weapon vectors are current, see CUnit::UpdateWeaponVectors
		if (weaponDef->sweepFire) {
			// needed for first call to GetFireDir() when new sweep starts after inactivity
			sweepFireState.SetSweepTempDir((weaponMuzzlePos - aimFromPos).SafeNormalize());
		}
	}
}

float CBeamLaser::GetPredictedImpactTime(const float3& p) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// beamburst tracks the target during the burst so there's no need to lead
	return (salvoSize * 0.5f * (1 - weaponDef->beamburst));
}

void CBeamLaser::UpdateSweep()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// sweeping always happens between targets
	if (!HaveTarget()) {
		sweepFireState.SetSweepFiring(false);
		return;
	}
	if (!weaponDef->sweepFire)
		return;

	#if (!SWEEPFIRE_ENABLED)
	return;
	#endif

	// if current target position changed, start sweeping through a new arc
	if (sweepFireState.StartSweep(currentTargetPos))
		sweepFireState.Init(currentTargetPos, weaponMuzzlePos);

	if (sweepFireState.IsSweepFiring())
		sweepFireState.Update(GetFireDir(true, false));

	// TODO:
	//   also stop sweep if angle no longer changes, spawn
	//   more intermediate beams for large angle and range?
	if (sweepFireState.StopSweep())
		sweepFireState.SetSweepFiring(false);

	if (!sweepFireState.IsSweepFiring())
		return;
	if (reloadStatus > gs->frameNum)
		return;

	/* FIXME: checking for the full amount but only consuming
	 * a fraction looks odd, could use a good looking at. */
	const auto team = teamHandler.Team(owner->team);
	if (!team->HaveResources(weaponDef->cost))
		return;
	if (!team->UseResources(weaponDef->cost / salvoSize))
		return;

	FireInternal(sweepFireState.GetSweepCurrDir());

	// FIXME:
	//   reloadStatus is normally only set in UpdateFire and only if CanFire
	//   (which is not true during sweeping, the integration should be better)
	reloadStatus = gs->frameNum + KT1::Core::UnitScript::LiveReload(reloadTime, owner->reloadSpeed, GAME_SPEED);
}

void CBeamLaser::KT1StunnedUpdate()
{
	if (salvoLeft == 0)
		return;
	CWeapon::KT1StunnedUpdate();
	if (salvoLeft == 0) {   // as in Update
		beamOn = false;
		cadence.Disable();
	}
}

void CBeamLaser::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	UpdatePosAndMuzzlePos();
	CWeapon::Update();

	// KT1 port 07-004 (CMB-013): the salvo is over; the next salvo's first shot re-enables the cadence
	if (salvoLeft == 0) {
		beamOn = false;
		cadence.Disable();
	}

	UpdateSweep();
}

float3 CBeamLaser::GetFireDir(bool sweepFire, bool scriptCall)
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 dir = currentTargetPos - weaponMuzzlePos;

	if (!sweepFire) {
		if (scriptCall) {
			dir = dir.SafeNormalize();
		} else {
			if (onlyForward && owner->unitDef->IsStrafingAirUnit()) {
				// [?] StrafeAirMovetype cannot align itself properly, change back when that is fixed
				dir = owner->frontdir;
			} else {
				if (salvoLeft == salvoSize - 1) {
					oldDir = (dir = dir.SafeNormalize());
				} else if (weaponDef->beamburst) {
					dir = dir.SafeNormalize();
				} else {
					dir = oldDir;
				}
			}

			dir += SalvoErrorExperience();
			dir.SafeNormalize();

			// NOTE:
			//  on units with (extremely) long weapon barrels the muzzle
			//  can be on the far side of the target unit such that <dir>
			//  would point away from it
			if ((currentTargetPos - weaponMuzzlePos).dot(currentTargetPos - owner->aimPos) < 0.0f) {
				dir = -dir;
			}
		}
	} else {
		// need to emit the sweeping beams from the right place
		// NOTE:
		//   this way of implementing sweep-fire is extremely bugged
		//   the intersection points traced by rays from the turning
		//   weapon piece do NOT describe a fluid arc segment between
		//   old and new target positions (nor even a straight line)
		//   --> animation scripts cannot be relied upon to smoothly
		//   vary pitch of the weapon muzzle piece so use workaround
		//
		dir = sweepFireState.GetSweepTempDir();
		dir.Normalize2D();

		const float3 tgtPos = float3(dir.x * sweepFireState.GetTargetDist2D(), 0.0f, dir.z * sweepFireState.GetTargetDist2D());
		const float tgtHgt = CGround::GetHeightReal(weaponMuzzlePos.x + tgtPos.x, weaponMuzzlePos.z + tgtPos.z);

		// NOTE: INTENTIONALLY NOT NORMALIZED HERE
		dir = (tgtPos + UpVector * (tgtHgt - weaponMuzzlePos.y));
	}

	return dir;
}

void CBeamLaser::FireImpl(const bool scriptCall)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// sweepfire must exclude regular fire (!)
	if (sweepFireState.IsSweepFiring())
		return;

	FireInternal(GetFireDir(false, scriptCall));
}

bool CBeamLaser::TestRange(const float3& tgtPos, const SWeaponTarget& trg) const
{
	float3 aimDir = (tgtPos - aimFromPos);
	const float targetDist = aimDir.LengthNormalize();

	if (weaponDef->supcomRangeHorizontal) {
		if (!Kt1InPlaneRange(tgtPos, trg)) // KT1: the original's range check, as every other gun
			return false;
	} else if (const auto shapedRange = GetShapedWeaponRange(aimDir, range); targetDist > shapedRange) {
		return false;
	}

	// NOTE: mainDir is in unit-space; KT1: a slaved weapon keeps a target outside its arc (SlavedAcquire)
	return Kt1ArcOk(CheckTargetAngleConstraint(aimDir, owner->GetObjectSpaceVec(mainDir)));
}

void CBeamLaser::FireInternal(float3 curDir)
{
	RECOIL_DETAILED_TRACY_ZONE;

	// KT1 port 07-004 (CMB-013): beam collision cadence, non-sweep only (the 07-077 hook's exclusion).
	// The first shot of a salvo enables the cadence, which primes it, so that shot checks at once;
	// steps that are not due fire nothing (their damage rides on the due shots, see Init).
	const bool cadenceOn = (cadence.intervalSteps >= 0 && !sweepFireState.IsSweepFiring());
	bool due = true;

	if (cadenceOn) {
		if (!beamOn) {
			cadence.Enable();
			beamOn = true;
		}
		due = cadence.Tick();
		if (!due)
			return;
	}

	float actualRange = range;

	/* FPS mode targeting essentially behaves as if with targetBorder=1,
	 * even for units without this property. The practical effect is that
	 * you can FPS a beamlaser turret and shoot units (esp. enemy turrets
 	 * of the same type) that normal target acquisition would refuse to.
	 *
	 * This arbitrary -5% range penalty aims to mitigate this. It relies
	 * on the relative sizes of hitvolumes being circa about that big in
	 * relation to unit ranges, which happens to be valid in games that
	 * keep FPS mode available.
  	 *
 	 * Long-term it would be good to do something definitive about FPS
    	 * mode (embrace or deprecate) but for now it doesn't hurt too much
       	 * to keep this. */
	float rangeMod = 1.0f - (0.05f * owner->UnderFirstPersonControl());

	bool tryAgain = true;
	bool doDamage = true;
	bool stoppedByProjectile = false;
	bool stoppedByShield = false;

	// KT1: from the muzzle to all that passes TestRange
	float maxLength = KT1::Core::Targeting::BeamReach(range, owner->pos.x, owner->pos.z, weaponMuzzlePos.x, weaponMuzzlePos.z,
		weaponDef->supcomRangeHorizontal) * rangeMod;
	float curLength = 0.0f;

	float3 curPos = weaponMuzzlePos;
	float3 hitPos;
	float3 newDir;

	// objects at the end of the beam
	CUnit* hitUnit = nullptr;
	CFeature* hitFeature = nullptr;
	CPlasmaRepulser* hitShield = nullptr;
	static std::vector<TraceRay::SShieldDist> hitShields;
	CollisionQuery hitColQuery;

	if (!sweepFireState.IsSweepFiring()) {
		curDir += (gsRNG.NextVector() * SprayAngleExperience());
		curDir.SafeNormalize();

		maxLength = GetShapedWeaponRange(curDir, maxLength);
	}
	else {
		// restrict the range when sweeping
		maxLength = std::min(maxLength, sweepFireState.GetTargetDist3D() * 1.125f);
	}


	uint32_t lastProjID = -1;
	for (int tries = 0; tries < 5 && tryAgain; ++tries) {
		// TraceRay returns -1 for a zero direction: a point-blank shot, the target border pos is our muzzle
		float beamLength = std::max(TraceRay::TraceRay(curPos, curDir, maxLength - curLength, collisionFlags, owner, hitUnit, hitFeature, &hitColQuery), 0.0f);

		if (hitUnit != nullptr && teamHandler.AlliedTeams(hitUnit->team, owner->team)) {
			if (sweepFireState.IsSweepFiring() && !sweepFireState.DamageAllies()) {
				doDamage = false; break;
			}
		}

		if (!weaponDef->waterweapon) {
			// terminate beam at water surface if necessary
			if ((curDir.y < 0.0f) && ((curPos.y + curDir.y * beamLength) <= 0.0f)) {
				beamLength = curPos.y / -curDir.y;

				hitUnit = nullptr;
				hitFeature = nullptr;
			}
		}

		// KT1 hook (07-077): a beam that touches a projectile destroys it at once (patch 3652 rules in
		// BeamHit.h) and stops there; first segment only, sweeping beams excluded (out of scope there).
		bool shieldsResolved = false;
		if (tries == 0 && !sweepFireState.IsSweepFiring()) {
			const auto customFlag = [](const WeaponDef* def, const char* key) {
				if (def == nullptr)
					return false;
				const auto it = def->customParams.find(key);
				return it != def->customParams.end() && (it->second == "1" || it->second == "true");
			};
			const bool beamIsDefense = customFlag(weaponDef, "supcom_defense_weapon");
			const SWeaponTarget& target = GetCurrentTarget();

			// cheap cull: a projectile centre outside the beam's box (grown by its contact radius) cannot touch it
			const float3 segEnd = curPos + curDir * beamLength;
			const float minX = std::min(curPos.x, segEnd.x), maxX = std::max(curPos.x, segEnd.x);
			const float minY = std::min(curPos.y, segEnd.y), maxY = std::max(curPos.y, segEnd.y);
			const float minZ = std::min(curPos.z, segEnd.z), maxZ = std::max(curPos.z, segEnd.z);

			CWeaponProjectile* hitProj = nullptr;
			float hitDist = beamLength;

			for (CProjectile* p : projectileHandler.GetActiveProjectiles(true)) {
				if (p == nullptr || p->deleteMe || !p->weapon)
					continue;

				CWeaponProjectile* wp = dynamic_cast<CWeaponProjectile*>(p);
				if (wp == nullptr)
					continue;

				// hitscan projectiles are beam/lightning visuals, not travelling projectiles: their
				// radius is the whole segment length and pos is the firing muzzle (WeaponProjectile.cpp),
				// and their collision is handled by the firing weapon, so they must never be beam victims
				if (wp->hitscan)
					continue;

				const float contactR = wp->radius + 0.25f;
				if (wp->pos.x < minX - contactR || wp->pos.x > maxX + contactR ||
						wp->pos.y < minY - contactR || wp->pos.y > maxY + contactR ||
						wp->pos.z < minZ - contactR || wp->pos.z > maxZ + contactR)
					continue;

				const int projTeam = static_cast<int>(wp->GetTeamID());
				const bool validTeam = teamHandler.IsValidTeam(projTeam);
				const bool sameArmy = validTeam && (projTeam == owner->team);
				const bool beamIsAlly = validTeam && teamHandler.AlliedTeams(projTeam, owner->team);
				const bool targetsThis = (target.type == Target_Intercept && target.intercept == wp);

				if (!KT1::Core::Projectiles::BeamMayHit(sameArmy, customFlag(wp->GetWeaponDef(), "supcom_missile"),
						beamIsDefense, targetsThis, (wp->GetCollisionFlags() & Collision::NOFRIENDLIES) != 0, beamIsAlly))
					continue;

				const float dist = KT1::Core::Projectiles::SegmentSphereDist(
					KT1::Core::Projectiles::V3{curPos.x, curPos.y, curPos.z},
					KT1::Core::Projectiles::V3{curDir.x, curDir.y, curDir.z}, beamLength,
					KT1::Core::Projectiles::V3{wp->pos.x, wp->pos.y, wp->pos.z}, contactR);
				if (dist < 0.0f || dist >= hitDist)
					continue;

				hitDist = dist;
				hitProj = wp;
			}

			// an accepting shield closer than the projectile stops/reflects the beam before it can
			// reach the projectile, so resolve shields first and only kill the projectile when it is
			// the closer obstacle; IncomingBeam consumes shield power, hence probe exactly once here
			// (setting shieldsResolved) and reuse the result in the shield handling below
			const float shieldLimit = (hitProj != nullptr ? hitDist : beamLength);
			bool shieldFound = false;

			hitShields.clear();
			TraceRay::TraceRayShields(this, curPos, curDir, shieldLimit, hitShields);

			for (const TraceRay::SShieldDist& sd: hitShields) {
				if (sd.dist < shieldLimit && sd.rep->IncomingBeam(this, curPos, curPos + (curDir * sd.dist), salvoDamageMult)) {
					beamLength = sd.dist;

					hitUnit = nullptr;
					hitFeature = nullptr;
					hitShield = sd.rep;
					shieldFound = true;
					break;
				}
			}

			// KT1 hook (08-058, CMB-009 v4 R9): no repulser shield took the beam, so a KT1 bubble on the
			// segment stops it at its surface and takes the pulse itself (no explosion below)
			if (!shieldFound) {
				const float from[3] = {curPos.x, curPos.y, curPos.z};
				const float dir[3] = {curDir.x, curDir.y, curDir.z};
				const float stop = KT1::ShieldsApi::BeamStop(weaponDef->id, owner->id, (collisionFlags & Collision::NOFRIENDLIES) == 0, from, dir, shieldLimit);

				if (stop >= 0.0f) {
					beamLength = stop;
					hitUnit = nullptr;
					hitFeature = nullptr;
					stoppedByShield = true;
				}
			}

			shieldsResolved = true;

			if (!shieldFound && !stoppedByShield && hitProj != nullptr) {
				beamLength = hitDist;
				hitUnit = nullptr;
				hitFeature = nullptr;
				hitProj->CollideShotDown(this);   // KT1 hook: Collision(this), and the effect knows

				stoppedByProjectile = true;
			}
		}

		// if the beam gets intercepted, this modifies newDir
		//
		// we do more than one trace-iteration and set dir to
		// newDir only in the case there is a shield in our way
		if (!shieldsResolved) {
			hitShields.clear();
			TraceRay::TraceRayShields(this, curPos, curDir, beamLength, hitShields);

			for (const TraceRay::SShieldDist& sd: hitShields) {
				if (sd.dist < beamLength && sd.rep->IncomingBeam(this, curPos, curPos + (curDir * sd.dist), salvoDamageMult)) {
					beamLength = sd.dist;

					hitUnit = nullptr;
					hitFeature = nullptr;
					hitShield = sd.rep;
					break;
				}
			}
		}

		// KT1 hook (07-007): collision-beam length (CMB-013 partial). An opted-in weapon
		// (supcom_collision_beam) re-traces to its swept reach on the collision interval and
		// stores the resolved length; the damage and visual paths below are untouched, and
		// sweeping beams are excluded as in the projectile hook above. The counter advances
		// once per shot: beamburst shots are one per tick, so this tracks the tick gate
		// while the weapon fires.
		if (tries == 0 && !sweepFireState.IsSweepFiring() && weaponDef != nullptr) {
			const auto customOn = [](const WeaponDef* def, const char* key) {
				const auto it = def->customParams.find(key);
				return it != def->customParams.end() && (it->second == "1" || it->second == "true");
			};
			const auto customNum = [](const WeaponDef* def, const char* key, float fallback) {
				const auto it = def->customParams.find(key);
				return (it == def->customParams.end()) ? fallback : (float)std::atof(it->second.c_str());
			};

			if (customOn(weaponDef, "supcom_collision_beam")) {
				const float reach = KT1::Core::Projectiles::ResolveReach(customNum(weaponDef, "supcom_max_beam_length", 0.0f), range);
				const int interval = std::max(0, int(customNum(weaponDef, "supcom_beam_collision_delay", 0.0f) * GAME_SPEED + 0.5f));
				const bool alive = (owner != nullptr && !owner->isDead);

				if (collisionTick < 0)
					collisionTick = interval; // enabling preloads the counter, so the first check is immediate

				const int prevTick = collisionTick;
				const bool due = KT1::Core::Projectiles::Due(interval, prevTick, true, alive);
				collisionTick = prevTick + 1;

				if (due) {
					const float sweep = KT1::Core::Projectiles::SweepLength(
						KT1::Core::Projectiles::V3{curPos.x, curPos.y, curPos.z},
						KT1::Core::Projectiles::V3{curDir.x, curDir.y, curDir.z}, reach);

					CUnit* entityUnit = nullptr;
					CFeature* entityFeature = nullptr;
					const float entityLen = TraceRay::TraceRay(curPos, curDir, sweep, collisionFlags | Collision::NOGROUND, owner, entityUnit, entityFeature);
					const float entityDist = ((entityUnit != nullptr || entityFeature != nullptr) && entityLen >= 0.0f && entityLen < sweep) ? entityLen : -1.0f;

					const float groundWaterLen = CGround::LineGroundWaterCol(curPos, curDir, sweep, true);
					const float surfaceDist = (groundWaterLen >= 0.0f && groundWaterLen < sweep) ? groundWaterLen : -1.0f;

					lastBeamLength = KT1::Core::Projectiles::ResolveLength(entityDist, surfaceDist, reach);
					collisionTick = 0;
				}
			}
		}

		// same as hitColQuery.GetHitPos() if no water or shield in way
		hitPos = curPos + curDir * beamLength;

		if (hitShield != nullptr && hitShield->weaponDef->shieldRepulser) {
			// reflect
			const float3 normal = (hitPos - hitShield->weaponMuzzlePos).Normalize();
			const float3 prjDir = normal * normal.dot(curDir) * 2.0f;

			newDir = curDir - prjDir;
			tryAgain = true;
			hitShield = nullptr;
		} else {
			tryAgain = false;
		}

		{
			const float baseAlpha  = weaponDef->intensity * 255.0f;
			const float startAlpha = (1.0f - (curLength             ) / maxLength);
			const float endAlpha   = (1.0f - (curLength + beamLength) / maxLength);

			ProjectileParams pparams = GetProjectileParams();
			pparams.pos = curPos;
			pparams.end = hitPos;
			pparams.ttl = weaponDef->beamLaserTTL;
			pparams.startAlpha = std::clamp(startAlpha * baseAlpha, 0.0f, 255.0f);
			pparams.endAlpha = std::clamp(endAlpha * baseAlpha, 0.0f, 255.0f);

			lastProjID = WeaponProjectileFactory::LoadProjectile(pparams);
		}

		curPos = hitPos;
		curDir = newDir;
		curLength += beamLength;
	}

	if (!doDamage)
		return;

	if (hitUnit != nullptr) {
		hitUnit->SetLastHitPiece(hitColQuery.GetHitPiece(), gs->frameNum);

		// FIXME? still assumes spherical CV's
		actualRange += (hitUnit->radius * weaponDef->targetBorder * (weaponDef->targetBorder > 0.0f));
	}

	// KT1 hook (07-077): a beam a projectile stopped does no damage itself (the projectile's own hit does);
	// KT1 hook (08-058): a beam a KT1 shield stopped does none either (the shield took the pulse in BeamStop)
	if (!stoppedByProjectile && !stoppedByShield && curLength < maxLength) {
		// make it possible to always hit with some minimal intensity (melee weapons have use for that)
		const float hitIntensity = std::max(weaponDef->minIntensity, 1.0f - curLength / (actualRange * 2.0f));

		const DamageArray& baseDamages = damages->GetDynamicDamages(weaponMuzzlePos, curPos);
		const DamageArray da = baseDamages * (hitIntensity * salvoDamageMult);
		const CExplosionParams params = {
			.pos                  = hitPos,
			.dir                  = curDir,
			.damages              = da,
			.weaponDef            = weaponDef,
			.owner                = owner,
			.hitObject            = ExplosionHitObject(hitUnit, hitFeature, hitShield),
			.craterAreaOfEffect   = damages->craterAreaOfEffect,
			.damageAreaOfEffect   = damages->damageAreaOfEffect,
			.edgeEffectiveness    = damages->edgeEffectiveness,
			.explosionSpeed       = damages->explosionSpeed,
			.gfxMod               = 1.0f,
			.maxGroundDeformation = 0.0f,
			.impactOnly           = weaponDef->impactOnly,
			.ignoreOwner          = weaponDef->noExplode || weaponDef->noSelfDamage,
			.damageGround         = true,
			.projectileID         = lastProjID
		};

		helper->Explosion(params);
	}

	// KT1 port 07-004 (CMB-013): a due, non-sweep shot of a retarget_on_miss weapon reports how it landed
	// (Hit and Irrelevant clear the count of misses, PARITY:faf-re entity/CollisionBeamEntity.cpp:386-392)
	if (due && !sweepFireState.IsSweepFiring() &&
			weaponDef->customParams.find("retarget_on_miss") != weaponDef->customParams.end()) {
		const bool hitTarget = (hitUnit == GetCurrentTarget().unit);
		const auto landed = KT1::Core::Projectiles::BeamEventOf(hitTarget, stoppedByProjectile || stoppedByShield || hitShield != nullptr);

		if (landed == KT1::Core::Projectiles::BeamEvent::Irrelevant)
			SupComTargeting::ShotLanded(owner->id, weaponNum, KT1::Core::Targeting::SHOT_STOPPED, gs->frameNum);
		else
			SupComTargeting::ShotLanded(owner->id, weaponNum, hitUnit ? hitUnit->id : KT1::Core::Targeting::SHOT_ON_NOTHING, gs->frameNum);
	}
}
