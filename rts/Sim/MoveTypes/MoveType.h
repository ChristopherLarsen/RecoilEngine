/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MOVETYPE_H
#define MOVETYPE_H

#include "System/creg/creg_cond.h"
#include "System/Object.h"
#include "System/float3.h"
#include "System/SpringMath.h"
#include "Sim/Misc/GlobalConstants.h"

#include <algorithm>

class CUnit;

class AMoveType : public CObject
{
	CR_DECLARE(AMoveType)

public:
	AMoveType(CUnit* owner);
	virtual ~AMoveType() {}

	virtual void StartMovingRaw(const float3 moveGoalPos, float moveGoalRadius) {}
	virtual void StartMoving(float3 pos, float goalRadius) = 0;
	virtual void StartMoving(float3 pos, float goalRadius, float speed) = 0;
	virtual void KeepPointingTo(float3 pos, float distance, bool aggressive) = 0;
	virtual void KeepPointingTo(CUnit* unit, float distance, bool aggressive);
	virtual void StopMoving(bool callScript = false, bool hardStop = false, bool cancelRaw = false) = 0;
	virtual bool CanApplyImpulse(const float3&) { return false; }
	virtual void LeaveTransport() {}
	virtual void Connect();
	virtual void Disconnect();

	// generic setter for Lua-writable values
	virtual bool SetMemberValue(unsigned int memberHash, void* memberValue);

	virtual void SetGoal(const float3& pos, float distance = 0.0f) { goalPos = pos; }
	virtual bool IsMovingTowards(const float3& pos, float, bool) const { return (pos == goalPos && progressState == Active); }
	virtual bool IsAtGoalPos(const float3& pos, float radius) const { return (pos.SqDistance2D(goalPos) < (radius * radius)); }

	// NOTE:
	//   SetMaxSpeed is ONLY called by LuaSyncedMoveCtrl now
	//   other code (CommandAI) modifies a unit's speed only
	//   through Set*Wanted*MaxSpeed
	// NOTE:
	//   clamped because too much code in the derived
	//   MoveType classes expects maxSpeed to be != 0
	virtual void SetMaxSpeed(float speed) { maxSpeed = std::max(0.001f, speed); }
	virtual void SetWantedMaxSpeed(float speed) { maxWantedSpeed = speed; }
	virtual void SetManeuverLeash(float leashLength) { maneuverLeash = leashLength; }
	virtual void SetWaterline(float depth) { waterline = depth; }

	virtual bool Update() = 0;
	virtual void SlowUpdate();
	void UpdateCollisionMap();
	void UpdateGroundBlockMap();

	virtual bool IsSkidding() const { return false; }
	virtual bool IsFlying() const { return false; }
	virtual bool IsReversing() const { return false; }
	virtual bool IsPushResistant() const { return false; }
	/// supcom: the unit is not pushed by colliding units (an idle unit holds its place), without push resistance's blocking
	virtual bool AtFullGoal() const { return false; } // KT1: at a goal that parked units cover, with no way in, its move not over yet (pr-move-89)
	virtual bool DrivesClosedIn() const { return false; } // KT1: closed in by standing units and driving out between them (MO14)
	virtual bool HoldsAgainstPush() const { return false; }
	virtual int RestSince() const { return 0x7fffffff; }   // KT1 hook: PTH-002 R8, the step it became idle (Core::Move::NOT_RESTED: not yet)
	virtual bool LineHeld(const float3& from, const float3& to) const { return false; }   // KT1 hook: MO3a, it plans round who stands on this line
	/// supcom: elmos the move type deliberately holds its unit above the surface (counted as contact)
	virtual float GetContactLift() const { return 0.0f; }
	virtual bool IsPushResitanceBlockActive() const { return false; }

	bool UseHeading(      ) const { return (useHeading    ); }
	bool UseHeading(bool b)       { return (useHeading = b); }

	bool UseWantedSpeed(bool groupOrder) const { return useWantedSpeed[groupOrder]; }

	float GetMaxSpeed() const { return maxSpeed; }
	float GetMaxSpeedDef() const { return maxSpeedDef; }
	float GetMaxWantedSpeed() const { return maxWantedSpeed; }
	float GetManeuverLeash() const { return maneuverLeash; }
	float GetWaterline() const { return waterline; }

	virtual float GetGoalRadius(float s = 0.0f) const { return SQUARE_SIZE; }
	// The distance the unit will move before stopping,
	// starting from given speed and applying maximum
	// brake rate.
	virtual float BrakingDistance(float speed, float rate) const {
		const float time = speed / std::max(rate, 0.001f);
		const float dist = 0.5f * rate * time * time;
		return dist;
	}

	static float CalcScriptMoveRate(float speed, float maxSpeed, float nsteps) { return std::clamp(math::floor((speed / maxSpeed) * nsteps), 0.0f, nsteps - 1.0f); }
	float CalcStaticTurnRadius() const;

	virtual void SyncWaypoints() {}
	virtual unsigned int GetPathId() { return 0; }
	virtual bool IsAtGoal() const { return false; }
	/// supcom: a loading or loaded transport holds its hover height over one place instead of landing (KT1 hook, MO9)
	virtual bool HoversInPlace() const { return false; }
	/// supcom: driving to its goal and not yet where it has to brake for it (KT1 hook, MOV-003 R2)
	virtual bool BrakesAhead() const { return false; }
	/// supcom: on its way through a goal with a further travel order behind it (KT1 hook): its own arrival ends the order
	virtual bool DrivesThrough() const { return false; }
	/// KT1: under way to a goal another unit stands on and not in its cell: within the goal radius it is not there yet
	virtual bool PressesAtTaken() const { return false; }
	// KT1 hook: M21P, it moves by a push alone, and does not look for contacts itself
	virtual bool BeingPushed() const { return false; }
	virtual int KT1FormationGroup() const { return 0; }   // KT1 hook MO3a: the formation it travels in, 0 none
	// KT1 hook: M27P, it reached a patrol point, and the next leg starts a tick of the original later
	virtual bool PatrolLegWaits() const { return false; }

public:
	CUnit* owner;

	float3 goalPos;
	float3 oldPos;                          // owner position at last Update()
	float3 oldSlowUpdatePos;                // owner position at last SlowUpdate()
	float3 oldCollisionUpdatePos;                // owner position at last SlowUpdate()

	enum ProgressState {
		Done   = 0,
		Active = 1,
		Failed = 2
	};
	ProgressState progressState = Done;

protected:
	float maxSpeed;                         // current maximum speed owner is allowed to reach (changes with eg. guard orders)
	float maxSpeedDef;                      // default maximum speed owner can reach (as defined by its UnitDef, never changes)
	float maxWantedSpeed;                   // maximum speed (temporarily) set by a CommandAI

	float maneuverLeash;                    // maximum distance before target stops being chased
	float waterline;

	bool useHeading = true;
	bool useWantedSpeed[2] = {true, true};  // if false, SelUnitsAI will not (re)set wanted-speed for {[0] := individual, [1] := formation} orders
};

#endif // MOVETYPE_H
