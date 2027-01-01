/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef WEAPON_H
#define WEAPON_H

#include <functional>
#include <vector>

#include "System/Object.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Projectiles/ProjectileParams.h"
#include "Sim/Weapons/WeaponTarget.h"
#include "System/float3.h"

class CUnit;
class CWeaponProjectile;
struct WeaponDef;

struct WeaponVectorsState {
	float3 relAimFromPos;
	float3 relWeaponMuzzlePos;
	float3 aimFromPos;
	float3 weaponMuzzlePos;
	float3 weaponDir;
};

class CWeapon : public CObject
{
	CR_DECLARE_DERIVED(CWeapon)

public:
	CWeapon(CUnit* owner = nullptr, const WeaponDef* def = nullptr);
	virtual ~CWeapon();
	virtual void Init();

	void SetWeaponNum(int num) { weaponNum = num; }
	void DependentDied(CObject* o) override;
	virtual void SlowUpdate();
	virtual void Update();

public:
	bool Attack(const SWeaponTarget& newTarget);
	void SetAttackTarget(const SWeaponTarget& newTarget); //< does no validity checks!
	void KT1PickAimSpot();   // KT1 hook: port 06-072, a new spot on the target it has
	void DropCurrentTarget();
	void AimScriptFinished(bool retCode) { angleGood = retCode; }

	bool HaveTarget() const { return (currentTarget.type != Target_None); }
	bool HaveUnitTarget() const { return (currentTarget.type == Target_Unit); }
	bool HavePosTarget() const { return (currentTarget.type == Target_Pos); }
	bool HaveDeniedInterceptTarget() const;

	const SWeaponTarget& GetCurrentTarget() const { return currentTarget; }
	const float3& GetCurrentTargetPos() const { return currentTargetPos; }

	virtual const float3& GetAimFromPos(bool useMuzzle = false) const { return (useMuzzle? weaponMuzzlePos: aimFromPos); }

	bool HasIncomingProjectile(int projID) const { return (std::find(incomingProjectileIDs.begin(), incomingProjectileIDs.end(), projID) != incomingProjectileIDs.end()); }
	void AddIncomingProjectile(int projID) { incomingProjectileIDs.push_back(projID); }

public:
	/// test if the weapon is able to attack an enemy/mapspot just by its properties (no range check, no FreeLineOfFire check, ...)
	virtual bool TestTarget(const float3& pos, const SWeaponTarget& trg) const;
	/// KT1 N1: whether this weapon can attack the unit on its layer now (target categories, under water), nothing else
	bool CanTargetLayer(const CUnit* unit) const;
	bool Kt1ShooterLayerHasTargets() const;   // KT1: a dived ship's deck guns have no target
	bool Kt1ModeOn() const;   // KT1 port 06-047
	/// test if the enemy/mapspot is in range/angle
	virtual bool TestRange(const float3& tgtPos, const SWeaponTarget& trg) const;
	/// test if something is blocking our LineOfFire
	virtual bool HaveFreeLineOfFire(const float3& srcPos, const float3& tgtPos, const SWeaponTarget& trg) const;

	virtual bool CanFire(bool ignoreAngleGood, bool ignoreTargetType, bool ignoreRequestedDir) const;

	bool TryTarget(const SWeaponTarget& trg) const;
	bool TryTargetRotate(const CUnit* unit, bool userTarget, bool manualFire);
	bool TryTargetRotate(float3 tgtPos, bool userTarget, bool manualFire);
	bool TryTargetHeading(short heading, const SWeaponTarget& trg);

	bool WantOwnerRotation() const { return onlyForward; }
public:
	bool CheckTargetAngleConstraint(const float3& worldTargetDir, const float3& worldWeaponDir) const;
	float3 GetTargetBorderPos(const CUnit* targetUnit, const float3& rawTargetPos, const float3& rawTargetDir) const;

	void AdjustTargetPosToWater(float3& tgtPos, bool attackGround) const;
	float3 GetUnitPositionWithError(const CUnit* unit) const;
	float3 GetUnitLeadTargetPos(const CUnit* unit) const;
	float3 GetLeadTargetPos(const SWeaponTarget& target) const;

	float TargetWeight(const CUnit* unit) const;

	static float GetStaticRange2D(const CWeapon* w, const WeaponDef* wd, float modHeightDiff, float modProjGravity);
	static float GetLiveRange2D(const CWeapon* w, const WeaponDef* wd, float modHeightDiff, float modProjGravity) { return (w->GetRange2D(0.0f, modHeightDiff)); }

	virtual float GetRange2D(float boost, float ydiff) const;
	virtual void UpdateProjectileSpeed(const float val) { projectileSpeed = val; }
	virtual void UpdateRange(const float val) { range = val; }

	bool AutoTarget();
	void AimReady(const int value);
	void Fire(const bool scriptCall);

	float ExperienceErrorScale() const;
	float MoveErrorExperience() const;
	float AccuracyExperience() const { return (accuracyError * ExperienceErrorScale()); }
	float SprayAngleExperience() const { return (sprayAngle * ExperienceErrorScale()); }
	float3 KT1Sprayed(const float3& launch) const;   // KT1 hook: CO3, a launch direction or velocity turned by the shot's own spread
	float3 SalvoErrorExperience() const { return (salvoError * ExperienceErrorScale()); }

	bool StopAttackingTargetIf(const std::function<bool(const SWeaponTarget&)>& pred);
	bool StopAttackingAllyTeam(const int ally);

	bool IsFastAutoRetargetingEnabled() const { return fastAutoRetargeting; }
	void UpdateWeaponErrorVector();
	void UpdateWeaponVectors();
	static bool TargetUnderWater(const float3& tgtPos, const SWeaponTarget&);   // KT1 hook: public, V19 (Rules/AMove)

protected:
	bool Kt1InPlaneRange(const float3& tgtPos, const SWeaponTarget& trg) const;   // KT1: RangeGate, the original's range check
	bool Kt1ArcOk(bool inArc) const;   // KT1: SlavedAcquire, the arc test a slaved weapon passes
	virtual void FireImpl(const bool scriptCall) {}
	virtual void UpdateWantedDir();
	virtual float GetPredictedImpactTime(const float3& p) const; //< how long time we predict it take for a projectile to reach target

	ProjectileParams GetProjectileParams();
	static bool TargetInWater(const float3& tgtPos, const SWeaponTarget&);

	void UpdateWeaponPieces(const bool updateAimFrom = true);
	float3 GetLeadVec(const CUnit* unit) const;
	// KT1 hook: BAL-LEAD, the speed a travelling shot leaves with at a target this far off (flat); 0: its flight is not led in rounds
	virtual float KT1ShotSpeed(float flatDist) const { return projectileSpeed; }
	virtual bool KT1GravityShot() const { return false; }   // the shot is a shell that falls and does not steer
	float KT1LeadSteps(const CUnit* unit, float speedMult) const;
	float GetAccuratePredictedImpactTime(const float3& targetPos, const float3& targetSpeed) const;
	float GetSafeInterceptTime(const float3& targetPos, const float3& targetSpeed) const;

	float GetShapedWeaponRange(const float3& dir, float maxLength) const;
private:
	WeaponVectorsState SaveWeaponVectors() const;
	void LoadWeaponVectors(const WeaponVectorsState& wvs);

	void UpdateAim();
	void UpdateFire();
	bool UpdateStockpile();
	void UpdateSalvo();

	void UpdateInterceptTarget();
	bool AllowWeaponAutoTarget() const;
	bool Kt1TakePrimaryTarget();   // KT1: PrefersPrimaryWeaponTarget
	bool Kt1WaitsForPrimary() const;   // KT1 CO14: StopOnPrimaryWeaponBusy
	bool CobBlockShot() const;
	bool CheckAimingAngle() const;
	bool CanCallAimingScript(bool validAngle) const;
	int KT1AimKey() const;   // KT1: the current target's AimKey
	bool CallAimingScript(bool waitForAim);
	void HoldIfTargetInvalid();

	bool TryTarget(const float3& tgtPos, const SWeaponTarget& trg, bool preFire = false) const;
public:
	virtual void KT1StunnedUpdate() { if (salvoLeft > 0) UpdateSalvo(); }   // KT1 parity (RR-6): in place of Update while its unit is stunned

	CUnit* owner;
	CWeapon* slavedTo;                      // use this weapon to choose target

	const WeaponDef* weaponDef;

	const DynDamageArray* damages;

	int weaponNum;                          // ordering among owner's weapons

	int aimFromPiece;
	int muzzlePiece;

	int reaimTime;                          // time between successive reaims in ticks

	int reloadTime;                         // time between successive fires in ticks
	int reloadStatus;                       // next tick the weapon can fire again

	int salvoDelay;                         // delay between shots in a salvo
	int salvoSize;                          // number of shots in a salvo
	int projectilesPerShot;                 // number of projectiles per shot
	int nextSalvo;                          // when the next shot in the current salvo will fire
	int salvoLeft;                          // number of shots left in current salvo
	int salvoWindup;                        // delay before first shot (in frames)
	int ttl;                                // flight time for most projectile type weapons except for Starburst

	float range;
	float projectileSpeed;
	float accuracyError;                    // inaccuracy of whole salvo
	float sprayAngle;                       // inaccuracy of individual shots inside salvo
	float predictSpeedMod;                  // how the weapon predicts the speed of the units goes -> 1 when experience increases

	bool hasBlockShot;                      // set when the script has a BlockShot() function for this weapon
	bool hasTargetWeight;                   // set when there's a TargetWeight() function for this weapon
	bool angleGood;                         // set when script indicated ready to fire
	bool avoidTarget;                       // set when the script wants the weapon to pick a new target, reset once one has been chosen
	bool onlyForward;                       // can only fire in the forward direction of the unit (for aircraft mostly?)
	bool doTargetGroundPos;                 // (used for bombers) target the ground pos under the unit instead of the center aimPos
	bool noAutoTarget;
	bool alreadyWarnedAboutMissingPieces;

	unsigned int badTargetCategory;         // targets in this category get a lot lower targeting priority
	unsigned int onlyTargetCategory;        // only targets in this category can be targeted (default 0xffffffff)

	float buildPercent;                     // how far we have come on building current missile if stockpiling
	int numStockpiled;                      // how many missiles we have stockpiled
	int numStockpileQued;                   // how many weapons the user have added to our que

	int lastAimedFrame;                     // when the last AimWeapon script callin was performed
	int lastTargetRetry;                    // when we last recalculated target selection

	float maxForwardAngleDif;               // for onlyForward/!turret weapons, max. angle between owner->frontdir and (targetPos - owner->pos) (derived from UnitDefWeapon::maxAngleDif)
	float maxMainDirAngleDif;               // for !onlyForward/turret weapons, max. angle from <mainDir> the weapon can aim (derived from WeaponDef::tolerance)

	float heightBoostFactor;                // controls cannon range height boost. default: -1 -- automatically calculate a more or less sane value
	float autoTargetRangeBoost;

	unsigned int avoidFlags;
	unsigned int collisionFlags;

	float3 relAimFromPos;                   // aimFromPos relative to the unit
	float3 aimFromPos;                      // absolute weapon pos
	float3 relWeaponMuzzlePos;              // position of the firepoint
	float3 weaponMuzzlePos;
	float3 weaponDir;
	float3 mainDir;                         // main aiming-direction of weapon
	float3 wantedDir;                       // norm(currentTargetPos - weaponMuzzlePos)
	float3 lastRequestedDir;                // last angle we called the script with

	float3 salvoError;                      // error vector for the whole salvo
	float3 errorVector;
	float3 errorVectorAdd;

	float muzzleFlareSize;                  // size of muzzle flare if drawn

	float weaponAimAdjustPriority;
	bool fastAutoRetargeting;
	bool fastQueryPointUpdate;
	unsigned int accurateLeading;
	unsigned int burstControlWhenOutOfArc;
	float kt1SprayStill;                    // KT1 port 06-108: the spray at rest and while moving (< 0: none)
	float kt1SprayMoving;
	bool kt1WasMoving;
	bool kt1SalvoStopsOnLoss;               // KT1 port 06-111: customParams.salvo_stops_on_target_loss
	bool kt1BeamEndsOnLoss = false;         // KT1: customParams.beam_ends_on_target_loss, a timed beam (FiringSpread.h BeamGoesOut)
	void Kt1PutBeamOut();
	int kt1AimedKey;                        // KT1: the target the aim script was last asked for (AimKey)
	float kt1ReaimStepSq;                   // KT1 DS-000108: the bearing change that asks for a new aim (ReaimStepSq; -1: stock)
	float3 kt1AimedLocal;                   // KT1 DS-000108: the direction last asked for, in the hull's frame
	int kt1RackLeft;                        // KT1: the shots a cut-short rack keeps (RackReloadTimeout)
	int kt1RackUntil;                       // KT1: the frame they are dropped
	int kt1RackTimeout;                     // KT1: customParams.rack_timeout, frames
	int kt1RackReload = 0;                  // KT1: customParams.rack_reload, frames: how long the rack holds the unit busy
	int kt1BusyFrom = 0, kt1BusyUntil = 0;  // KT1: the frames this weapon holds its unit busy (WeaponBusy.h)
	void Kt1HoldBusy(int until);            // KT1: a charge or an unpack holds the unit until that frame
	int kt1GroundShots = 0;                 // KT1 hook: PARITY:MOVE-ATK-1 shots at the ground point below
	float kt1GroundX = 0.0f, kt1GroundZ = 0.0f;
	int kt1AimPiece;                        // KT1 hook: port 06-072 what it aims at on its target (Rules/AimBones: a piece index, -1 stock, <= -2 a point)
	bool kt1Off;                            // KT1 port 06-075/06-047: switched off (no aim, no fire) until a rule turns it on
	bool kt1WorkGated = false;              // KT1 hook: V19 a command unit's fitted weapon: also off while the unit works
	int kt1OffWhileSlot = 0;                // KT1 hook: V19 customParams off_while_target: off while the gun in this slot (from 1) has a unit
	bool kt1SharedClock = false;            // KT1 hook: V19 customParams sniper_mode: the two modes share one fire clock
	int kt1SlowUntil = 0;                   // KT1 hook: V19 the sniper gun's own shot slows the unit until this frame
	bool Kt1GunUnderWater() const;          // KT1: its muzzle, not the unit's feet, is under water (Core/Projectiles/WaterGun.h)
	bool Kt1SwitchedOff() const;            // KT1: kt1Off, V19's work hold, or off for another gun's target
	signed char kt1Mode;                    // KT1 port 06-047: -1 any; 0 fires only while the unit is off, 1 only while on (on/off toggle)
	bool kt1Kamikaze;                       // KT1 port 06-044: firing kills the owner (suicide attack)
	bool kt1TargetBeam;                     // KT1 port 06-046: draw a targeting beam to the target (anti-air)
	bool kt1PrefersPrimary;                 // KT1: customParams.prefers_primary, the original's PrefersPrimaryWeaponTarget
	bool kt1SlavedToBody;   // KT1: customParams slaved_to_body (SlavedAcquire)

protected:
	SWeaponTarget currentTarget;
	float3 currentTargetPos;

	// projectiles that are on the way to our interception zone
	// (eg. nuke toward a repulsor, or missile toward a shield)
	std::vector<int> incomingProjectileIDs;
};

#endif /* WEAPON_H */
