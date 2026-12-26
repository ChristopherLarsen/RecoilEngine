/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _BUILDER_CAI_H_
#define _BUILDER_CAI_H_

#include "MobileCAI.h"
#include "Game/KT1/Core/Builders/WorkTarget.h" // KT1 hook: OR9b
#include "Sim/Units/BuildInfo.h"
#include "System/Misc/BitwiseEnum.h"
#include "System/UnorderedSet.hpp"

#include <vector>

class CUnit;
class CBuilder;
class CFeature;
class CSolidObject;
class CWorldObject;
struct Command;
struct UnitDef;


class CBuilderCAI : public CMobileCAI
{
public:
	CR_DECLARE(CBuilderCAI)
	CBuilderCAI(CUnit* owner);
	CBuilderCAI();
	~CBuilderCAI();

	void PostLoad();

	int GetDefaultCmd(const CUnit* unit, const CFeature* feature);
	void SlowUpdate();

	void FinishCommand();
	void InterruptWork();   // KT1 10-057: accepted edits that replace the active order
	bool KT1Producing();    // KT1 hook: SPC-015, a mobile factory with a product to make
	void KT1Resume(int product);   // V19: the order of a product kept over an owner change, paused
	void GiveCommandReal(const Command& c, bool fromSynced = true);
	void BuggerOff(const float3& pos, float radius);
	bool TargetInterceptable(const CUnit* unit, float uspeed);

	void ExecuteBuildCmd(Command& c);
	void ExecutePatrol(Command& c);
	void ExecuteFight(Command& c);
	void ExecuteGuard(Command& c);
	void ExecuteStop(Command& c);
	virtual void ExecuteRepair(Command& c);
	virtual void ExecuteCapture(Command& c);
	virtual void ExecuteReclaim(Command& c);
	virtual void ExecuteResurrect(Command& c);
	virtual void ExecuteRestore(Command& c);

	bool ReclaimObject(CSolidObject* o);
	bool ResurrectObject(CFeature* feature);

	bool IsInBuildRange(const CWorldObject* obj) const;
	bool IsInBuildRange(const float3& pos, const float radius) const;
	float GetBuildRange(const float targetRadius) const;
	KT1::Core::Builders::WorkStep KT1WorkStep(const Command& c, const CUnit* unit, KT1::Core::Builders::WorkOn kind, bool working);   // KT1 hook: OR9b
	bool HasCurrentBuild() const;
	bool KT1RunsWhilePaused(const Command& c) const;   // KT1 hook: DS-000202
	bool KT1PausedOnUnitReclaim(int unitID) const;     // KT1 hook: paused, and the order behind the pause reclaims this unit
	bool GetCurrentBuildCommandTag(unsigned int& commandTag) const;

public:
	spring::unordered_set<int> buildOptions;

private:
	enum ReclaimOptions {
		REC_NORESCHECK = 1<<0,
		REC_UNITS      = 1<<1,
		REC_NONREZ     = 1<<2,
		REC_ENEMY      = 1<<3,
		REC_ENEMYONLY  = 1<<4,
		REC_SPECIAL    = 1<<5
	};
	typedef Bitwise::BitwiseEnum<ReclaimOptions> ReclaimOption;

private:
	/**
	 * @param pos position where to reclaim
	 * @param radius radius to search for objects to reclaim
	 * @param cmdopts command options
	 * @param recoptions reclaim optioons
	 */
	bool FindReclaimTargetAndReclaim(const float3& pos, float radius, unsigned char cmdopt, ReclaimOption recoptions);
	/**
	 * @param freshOnly reclaims only corpses that have rez progress or all the metal left
	 */
	bool FindResurrectableFeatureAndResurrect(const float3& pos, float radius, unsigned char options, bool freshOnly);

	/**
	 * @param builtOnly skips units that are under construction
	 */
	bool FindRepairTargetAndRepair(const float3& pos, float radius, unsigned char options, bool attackEnemy, bool builtOnly);
	/**
	 * @param pos         position where to search for units to capture
	 * @param radius      radius in which are searched units to capture
	 * @param options     command options
	 * @param healthyOnly only capture units with capture progress or 100% health remaining
	 */
	bool FindCaptureTargetAndCapture(const float3& pos, float radius, unsigned char options, bool healthyOnly);

	int FindReclaimTarget(const float3& pos, float radius, unsigned char cmdopt, ReclaimOption recoptions, float bestStartDist = 1.0e30f) const;

	bool MoveInBuildRange(const CWorldObject* obj, const bool checkMoveTypeForFailed = false);
	bool MoveInBuildRange(const float3& pos, float radius, const bool checkMoveTypeForFailed = false, float standRange = -1.0f);   // KT1 hook: standRange, where a hovering builder circles
	bool KT1FacesRepair(const CUnit* unit);   // KT1 hook: BP3a, the body turns to the target first
	bool KT1StandWalk(const UnitDef* def, const float3& pos, int facing, float objRadius, bool clear);
	bool KT1WorkOrder(const Command& c, bool& outOfRange) const;
	bool KT1PausedUpdate();   // KT1 hook: DS-000202
	// KT1 hook (SPC-015 R1): a mobile factory's products stand behind its other orders and are made beside them
	bool KT1MobileFactory();
	bool KT1Product(const Command& c) const;
	CCommandQueue::iterator KT1NextProduct();
	void KT1OrdersFirst();
	void KT1BuildBeside();
	void KT1GiveMobileFactory(const Command& c, bool fromSynced);

	bool IsBuildPosBlocked(const BuildInfo& bi, const CUnit** nanoFrame) const;
	bool IsBuildPosBlocked(const BuildInfo& bi) const {
		const CUnit* u = nullptr;
		return IsBuildPosBlocked(build, &u);
	}

	void CancelRestrictedUnit();
	bool OutOfImmobileRange(const Command& cmd) const;
	/// add a command to reclaim a feature that is blocking our build-site
	void ReclaimFeature(CFeature* f);

	inline float f3Dist(const float3& a, const float3& b) const {
		return range3D ? a.distance(b) : a.distance2D(b);
	}
	inline float f3SqDist(const float3& a, const float3& b) const {
		return range3D ? a.SqDistance(b) : a.SqDistance2D(b);
	}
	//inline float f3Len(const float3& a) const {
	//	return range3D ? a.Length() : a.Length2D();
	//}
	//inline float f3SqLen(const float3& a) const {
	//	return range3D ? a.SqLength() : a.SqLength2D();
	//}

	float GetBuildOptionRadius(const UnitDef* unitdef, int cmdId);

private:
	CBuilder* ownerBuilder;

	bool building;
	BuildInfo build;

	int cachedRadiusId;
	float cachedRadius;

	int buildRetries;
	int randomCounter; ///< used to balance intervals of time intensive ai optimizations

	int lastPC1; ///< helps avoid infinite loops
	int lastPC2;
	int lastPC3;

	// KT1 ORD-004: the patrol leg (its point) and the frame it began, for the leg's arrival
	float3 kt1LegGoal = -OnesVector;
	int kt1LegStart = 0;

	// KT1 BLD-005 R7: where the builder stands for the current build order; state 0 not chosen, 1 walking there,
	// 2 done (or none); the frame the walk began
	float3 kt1Stand = ZeroVector;
	int kt1StandState = 0;
	int kt1StandFrame = 0;       ///< when it last got on: the walk's start, or its last two squares
	float3 kt1StandFrom;         ///< where it was then; a flier: at the last look
	int kt1StandTries = 0;
	bool KT1StandHeld(float& x, float& z, float& hx, float& hz) const;   ///< the spot it is walking to, and half its size there
	int kt1StandUnit = -1;   // the unit a repair order walks up to (its factory when that is guarded)
	// KT1 OR9b: the player's repair, capture or reclaim of a unit under way (its tag), and where that unit was when the walk
	// was aimed or the last work was done
	unsigned int kt1WorkTag = 0;
	float3 kt1WorkPos = ZeroVector;
	bool kt1PauseLifted = false;   // DS-000202: this update runs the order behind the pause

	int kt1Mobile = -1;            // KT1MobileFactory's answer; -1: not asked since the start or a load
	bool kt1KeepProduct = false;   // an order for the vehicle is being taken: the product in the making goes on

	bool range3D;
};

#endif // _BUILDER_CAI_H_
