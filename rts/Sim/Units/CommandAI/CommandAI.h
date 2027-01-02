/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include <functional>
#include <vector>

#include "System/Object.h"
#include "CommandDescription.h"
#include "CommandQueue.h"
#include "System/float3.h"
#include "System/UnorderedSet.hpp"

class CUnit;
class CFeature;
class CWeapon;
struct Command;

class CCommandAI : public CObject
{
	CR_DECLARE(CCommandAI)

public:
	CCommandAI(CUnit* owner);
	CCommandAI();
	virtual ~CCommandAI();

	void* GetPreallocContainer() { return owner; }  // creg

	void DependentDied(CObject* o);

	static void InitCommandDescriptionCache();
	static void KillCommandDescriptionCache();

	inline void SetOrderTarget(CUnit* o);

	virtual void AddDeathDependence(CObject* o, DependenceType dep);
	virtual void DeleteDeathDependence(CObject* o, DependenceType dep);
	void AddCommandDependency(const Command& c);
	void ClearCommandDependencies();

	// these both feed into GiveCommandReal()
	void GiveCommand(const Command& c,                bool fromSynced = true              ); // sim
	void GiveCommand(const Command& c, int playerNum, bool fromSynced       , bool fromLua); // net,Lua

	void ClearTargetLock(const Command& fc);
	const CWeapon* KT1GroundWeapon(const float3& point) const;   // KT1 hook: OR4a, the weapon whose tries count
	void WeaponFired(CWeapon* weapon, const bool searchForNewTarget, bool raiseEvent = true);

	virtual bool CanWeaponAutoTarget(const CWeapon* weapon) const { return true; }
	virtual int GetDefaultCmd(const CUnit* pointed, const CFeature* feature);
	virtual void SlowUpdate();
	virtual void GiveCommandReal(const Command& c, bool fromSynced = true);
	virtual void FinishCommand();

	virtual void BuggerOff(const float3& pos, float radius) {}
	virtual void StopMove() {}

	void StopAttackingTargetIf(const std::function<bool(const CUnit*)>& pred);
	void StopAttackingAllyTeam(int ally);

	/**
	 * @brief Determines if c will cancel a queued command
	 * @return true if c will cancel a queued command
	 */
	bool WillCancelQueued(const Command& c) const;
	bool HasCommand(int cmdID) const;
	bool HasMoreMoveCommands(bool skipFirstCmd = true) const;

	int CancelCommands(const Command& c, CCommandQueue& queue, bool& first);
	/**
	 * @brief Finds the queued command that would be canceled by the Command c
	 * @return An iterator pointing at the command, or commandQue.end(),
	 *   if no such queued command exists
	 */
	CCommandQueue::const_iterator GetCancelQueued(const Command& c, const CCommandQueue& queue) const;
	/**
	 * @brief Returns commands that overlap c, including commands canceled by c
	 * @return a vector containing commands that overlap c
	 */
	std::vector<Command> GetOverlapQueued(const Command& c) const;
	std::vector<Command> GetOverlapQueued(const Command& c, const CCommandQueue& queue) const;

	const std::vector<const SCommandDescription*>& GetPossibleCommands() const { return possibleCommands; }

	/**
	 * @brief Causes this CommandAI to execute the attack order c
	 */
	virtual void ExecuteAttack(Command& c);

	/**
	 * @brief executes the stop command c
	 */
	virtual void ExecuteStop(Command& c);

	void UpdateCommandDescription(unsigned int cmdDescIdx, const Command& cmd);
	void UpdateCommandDescription(unsigned int cmdDescIdx, SCommandDescription&& modCmdDesc);
	void InsertCommandDescription(unsigned int cmdDescIdx, SCommandDescription&& cmdDesc);
	bool RemoveCommandDescription(unsigned int cmdDescIdx);

	void UpdateNonQueueingCommands();

	void SetCommandDescParam0(const Command& c);
	bool ExecuteStateCommand(const Command& c);

	void ExecuteInsert(const Command& c, bool fromSynced = true);
	void ExecuteRemove(const Command& c);

	void AddStockpileWeapon(CWeapon* weapon);
	void StockpileChanged(CWeapon* weapon);
	void UpdateStockpileIcon();
	bool CanChangeFireState() const;

	virtual bool AllowedCommand(const Command& c, bool fromSynced);

	CWeapon* stockpileWeapon;

	std::vector<const SCommandDescription*> possibleCommands;
	spring::unordered_set<int> nonQueingCommands;

	CCommandQueue commandQue;

	int lastUserCommand;
	int lastFinishCommand;
	// how many more FinishCommand calls may re-enter SlowUpdate this frame
	int finishCommandBudget;

	CUnit* owner;
	CUnit* orderTarget;

	bool targetDied;
	bool repeatOrders;
	bool kt1RemovingFront = false; // KT1 hook: 11-028 consumed by the current FinishCommand only
	bool kt1GroundDone = false;    // KT1 hook: OR4a, consumed by the current FinishCommand only
	int lastSelectedCommandPage;
	int kt1GroundShots = 0;          // KT1 hook DS-000032: KT1GroundWeapon's salvos at the front ground attack
	unsigned kt1GroundShotsTag = 0;  // the front order those shots count for
	bool KT1OrdersFalse(const CUnit* target) const; // KT1 hook IN2: the front order is the player's attack on this false contact, and it lasts
	int kt1PickedTarget = -1;        // KT1 hook IN2: the target this unit took by itself, until its attack on it ends
	unsigned int kt1PickedTag = 0;   // and that attack's tag; an aircraft's goes by the target alone, until a player's order on it
	bool KT1TookIt(const Command& c) const;
	void KT1Takes(const Command& attack);
	static void KT1SetGone(const CUnit* unit); // the unit about to be deleted
	virtual bool KT1FollowsLost(const CUnit* target) const { return KT1OrdersFalse(target); } // KT1 hook IN2: the front order keeps this target with no contact
	int inCommand;
	// KT1 hook IN2: the target of an ordered attack is gone (Core/Orders/LostContact.h)
	bool KT1OntoGhost(int target, int def, const float3& pos);     // the orders on it go on at what the army still knows of it; true: the front one did
	bool KT1EndsAtKill();              // the front attack's target was killed: the order ended or goes on at its ghost
	bool KT1GhostOver();               // the front attack was on a ghost that no longer stands: the order ended
	virtual bool KT1DriveOn() { return false; } // a drive to the last spot is queued behind the front order
	void KT1RemoveFront();             // the front order goes and is not repeated
	bool IsAttackCapable() const;   // public: KT1's order rules ask it
	float3 KT1PatrolAnchor(bool shift) const; // KT1 hook: where a new patrol starts (queue tail with shift, else here)   // public: KT1Formations calls it
	void KT1GiveRallyOrder(const Command& c); // KT1 hook ORD-004 v14 R16: a factory rally order given on as the player's
protected:
	bool HandleBuildOptionInsertion(int cmdId);
	bool HandleBuildOptionRemoval(int cmdId);
	// return true by default so non-AirCAI's trigger FinishCommand
	virtual bool SelectNewAreaAttackTargetOrPos(const Command& ac) { return true; }

	bool SkipCrashingTarget(const CUnit* target) const;
	bool SkipParalyzeTarget(const CUnit* target) const;

	void GiveAllowedCommand(const Command& c, bool fromSynced = true);
	bool KT1PatrolInsert(const Command& c); // KT1 hook: 11-024
	void GiveWaitCommand(const Command& c);
	/**
	 * @brief Returns the command that keeps the unit close to the path
	 * @return a Fight Command with 6 arguments, the first three being where to
	 *   return to (the current position of the unit), and the second being
	 *   the location of the original command.
	 */
	void PushOrUpdateReturnFight(const float3& cmdPos1, const float3& cmdPos2);
	int UpdateTargetLostTimer(int unitID);
	void DrawDefaultCommand(const Command& c) const;

private:
	// FIXME make synced?
	spring::unsynced_set<CObject*> commandDeathDependences;
	/**
	 * continuously set to some non-zero value while target is in radar
	 * decremented by 1 every SlowUpdate (!), command is canceled when
	 * timer reaches 0
	 */
	int targetLostTimer;
};

inline void CCommandAI::SetOrderTarget(CUnit* o) {
	if (orderTarget != NULL) {
		// NOTE As we do not include Unit.h,
		//   the compiler does not know that CUnit derives from CObject,
		//   and thus we can not use static_cast<CObject*>(...) here.
		DeleteDeathDependence(reinterpret_cast<CObject*>(orderTarget), DEPENDENCE_ORDERTARGET);
	}
	orderTarget = o;
	if (orderTarget != NULL) {
		AddDeathDependence(reinterpret_cast<CObject*>(orderTarget), DEPENDENCE_ORDERTARGET);
	}
}
