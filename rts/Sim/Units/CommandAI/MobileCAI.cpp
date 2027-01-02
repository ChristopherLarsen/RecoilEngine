/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "MobileCAI.h"
#include "Game/KT1/Core/Orders/DefFacts.h" // KT1 hook: RR-21 a patrol chase ends
#include "Game/KT1/Core/Orders/GroundTries.h"
#include "Game/KT1/Core/Lifecycle/Detonator.h" // KT1 hook: SP6b a walking bomb takes no enemy of its own
#include "Game/KT1/Core/Orders/DefFacts.h" // KT1 hook: IN2 the direct-fire class
#include "Game/KT1/Core/Orders/LostContact.h" // KT1 hook: IN2 an ordered attack outlasts the contact
#include "Game/KT1/Core/Common/PerStep.h" // KT1 hook: SIM-10HZ, counts and speeds set at 30 steps a second
#include "Game/KT1/Core/Common/Rate.h" // KT1 hook: SIM-10HZ
#include "Game/KT1/Core/Orders/GuardRules.h" // KT1 hook: KT1-NEXT-1317 guard ends aboard a transport
#include "Game/KT1/Core/Cargo/CargoRoom.h"
#include "Game/KT1/Core/Cargo/DropSearch.h"
#include "Game/KT1/Core/Orders/OrderTypes.h" // KT1 hook: IN2 the attack-move order
#include "Game/KT1/Core/Orders/ReachFor.h" // KT1 hook: hover range by target layer (DS-000083)
#include "Game/KT1/Rules/Orders/AttackReach.h" // KT1 hook: N45 the weapon that sets where an attack stops
#include "Game/KT1/Core/Orders/QueueRemoval.h" // KT1 hook: a failed move gets no waypoint step (PTH-002 R11)
#include "Game/KT1/Core/Carry/Attachment.h"
#include "Game/KT1/Rules/Common/Doors.h"      // KT1 hook: ferry marker right-click
#include "Game/KT1/Rules/AMove/AMoveApi.h" // KT1 hook: IN2 an attack-move's own target
#include "Game/KT1/Rules/Orders/OrdersApi.h" // KT1 hook: ferry marker right-click; patrol pursuit (ORD-004 R8); attack stop (ORD-003 R13)
#include "Game/KT1/Rules/Pickup/PickupApi.h" // KT1 hook: MO10 the riders of one load rise together
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: a formation ends its patrol and attack-move legs together (FRM-006 R10)
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h" // KT1 hook: IN2 false contacts
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h" // KT1 hook: layer approach stop (11-130)
#include "Lua/SupComTargeting.h" // supcom
#include "ExternalAI/EngineOutHandler.h"
#include "Game/GameHelper.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/HoverAirMoveType.h"
#include "Sim/MoveTypes/SupComAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "Rendering/Models/3DModel.hpp"
#include "System/Log/ILog.h"
#include "System/EventHandler.h"
#include "System/SpringMath.h"
#include "System/StringUtil.h"
#include <limits>
#include <assert.h>

#include "System/Misc/TracyDefs.h"

#define AUTO_GENERATE_ATTACK_ORDERS 1

// MobileCAI is not always assigned to aircraft
static AAirMoveType* GetAirMoveType(const CUnit* owner) {
	assert(owner->unitDef->IsAirUnit());

	if (owner->UsingScriptMoveType())
		return static_cast<AAirMoveType*>(owner->prevMoveType);

	return static_cast<AAirMoveType*>(owner->moveType);
}

static float CalcTargetRadius(const CUnit* targetUnit, float minRadius, float radiusMult) {
	if (targetUnit->unitDef->IsImmobileUnit()) {
		const float fpSqRadius = (Square(targetUnit->xsize) + Square(targetUnit->zsize));
		const float fpRadius = (math::sqrt(fpSqRadius) * 0.5f) * SQUARE_SIZE;

		// 2 * SQUARE_SIZE is a buffer to make sure SetGoal stays on pathable ground
		return (std::max(minRadius * radiusMult, fpRadius + 2 * SQUARE_SIZE));
	}

	return (minRadius * radiusMult);
}



// MOV-PAR M-9 (parity plan 3): an idle unit acquires targets out to this share of its reach (near the original's 1.05)
static constexpr float KT1_IDLE_TRACK = 1.04f;
// MOV-PAR M-14: an attacker closes to this share of its reach (the original stops at max range; was 0.9)
static constexpr float KT1_ATTACK_REACH = 0.98f;
// MOV-PAR M-14: the chase goal moves once the target has drifted this far from it (elmos; about 9.8 map units, 1.96 for aircraft)
static constexpr float KT1_RECHASE_DRIFT = 9.8f * SQUARE_SIZE;
static constexpr float KT1_RECHASE_DRIFT_AIR = 1.96f * SQUARE_SIZE;
// MOV-PAR M-14: a ground attacker's close-in goal lies at its reach less this, and its own arrival brakes it there (the original
// stops at max range; stopping when the weapon first reaches left it about a braking distance inside; the arrival itself runs
// about 0.9 map units past the goal, L17710)
static constexpr float KT1_CLOSE_IN_MARGIN = 0.0f;
// MOV-PAR M-14: a ground attacker closing on a still target starts to brake so that it stops at this share of its max range
// (the original stops at max range; braking only once the weapon reached left it about 2 map units inside: L17723)
static constexpr float KT1_STOP_REACH = 0.99f;

// KT1 hook: N45: the weapon that sets where an attack order stops, and its reach
using KT1::Orders::AttackWeaponOf;
using KT1::Orders::AttackReachOf;

// MOV-PAR M-14: the ground close-in goal on the line from the attacker to the target, at the reach less the margin (never nearer
// the target than its edge, as before for short weapons)
// MOV-PAR M-14 with ORD-003 v3 (F: an attack-move tank stops within the stopping band of its first target): a ground attacker
// stops at this share of its reach, but never farther out than the Orders stopping distance where one is set (elmos)
static float KT1GroundStopAt(const CUnit* owner, const CUnit* target, float share, bool manualOrder) {
	const float stop = KT1::Orders::AttackStopDistance(KT1::Doors::Now());
	const float reach = AttackReachOf(owner, target, manualOrder) * share;
	if (stop <= 0.0f) return reach;
	// 11-130: a torpedo approach past the global stop (60.5 mu) is not clamped back to that stop; the Api gives it only where the torpedo governs
	const float approach = KT1::AbilitiesApi::ApproachRangeOf(KT1::Doors::Now(), owner->id);
	return (approach > stop) ? std::max(reach, approach * share) : std::min(reach, stop);
}

static float3 KT1CloseInGoal(const CUnit* owner, const CUnit* target, const float3& targetPos, float edgeDist, bool manualOrder) {
	float3 norm = targetPos - owner->pos;
	norm.Normalize2D();
	const float reach = std::max(edgeDist, KT1GroundStopAt(owner, target, KT1_ATTACK_REACH, manualOrder) - KT1_CLOSE_IN_MARGIN);
	return targetPos - norm * reach;
}

// MOV-PAR M-14: the largest weapon minimum range (weapon customParams range_min, map units) the target is inside; 0: none,
// or another weapon has the target in its range (OR1b, PARITY:CAiAttackerImpl.cpp:1226-1251: too close only while none can shoot).
// Only weapons that may take this target count: a missile launcher's far minimum does not push a gun ship away
static float KT1InsideMinRange(const CUnit* owner, float dist, const SWeaponTarget& target) {
	float3 at = target.groundPos;
	if (target.type == Target_Unit) {
		const float3 mid = target.unit->midPos;
		at = mid;
	}
	float most = 0.0f;
	for (const CWeapon* w: owner->weapons) {
		if (dist > w->range || w->weaponDef->manualfire != target.isManualFire || w->weaponDef->interceptor != 0 || !w->TestTarget(at, target))
			continue;
		const auto it = w->weaponDef->customParams.find("range_min");
		const float r = (it != w->weaponDef->customParams.end()) ? std::strtof(it->second.c_str(), nullptr) * SQUARE_SIZE : 0.0f;
		if (dist >= r)
			return 0.0f;
		most = std::max(most, r);
	}
	return most;
}

// the place a unit that stands inside its weapons' minimum range backs off to, just past it, straight away from the target
static bool KT1BackOffGoal(const CUnit* owner, const float3& fromTarget, const SWeaponTarget& target, float3& goal) {
	const float dist = fromTarget.Length2D();
	const float minRange = KT1InsideMinRange(owner, dist, target);
	if (minRange <= 0.0f || owner->moveState == MOVESTATE_HOLDPOS || owner->unitDef->canfly)
		return false;
	const float3 away = (dist > 0.0f)? (fromTarget * XZVector / dist): owner->frontdir * -1.0f;
	goal = owner->pos + away * (minRange - dist + SQUARE_SIZE * 2.0f);
	return true;
}

// MOV-PAR M-9: the attack the idle search gave (GenerateAttackCmd: a temporary internal attack alone in the queue)
static bool KT1IdleAttack(bool tempOrder, const CCommandQueue& queue) {
	return (tempOrder && queue.size() == 1 && queue.front().GetID() == CMD_ATTACK && queue.front().IsInternalOrder());
}

// KT1 hook: ORD-004 R8, a patrol order is in the queue
static bool KT1OnPatrol(const CCommandQueue& queue) {
	for (const Command& c: queue) {
		if (c.GetID() == CMD_PATROL) return true;
	}
	return false;
}

// IN2: the attack-move, patrol or guard that goes on after the attack in front of it; nullptr: none
static const Command* KT1Errand(const CCommandQueue& queue) {
	if (queue.size() < 2) return nullptr;
	const int id = queue[1].GetID();
	return (id == CMD_FIGHT || id == CMD_PATROL || id == CMD_GUARD || id == KT1::Core::Orders::CUSTOM_GUARD_GROUND) ? &queue[1] : nullptr;
}

// REQ ORD-004 v6 R8: how far the unit is from its patrol route, the closed path through the queue's patrol points;
// the stock order line when the queue holds fewer than two
static float KT1RouteSqDist(const CCommandQueue& queue, const float3& pos, const float3& a, const float3& b) {
	float3 first, prev;
	int n = 0;
	float best = std::numeric_limits<float>::max();
	for (const Command& c: queue) {
		if (c.GetID() != CMD_PATROL || c.GetNumParams() < 3) continue;
		const float3 p = c.GetPos(0);
		if (n == 0) first = p;
		else best = std::min(best, pos.SqDistance2D(ClosestPointOnLine(prev, p, pos)));
		prev = p;
		++n;
	}
	if (n < 2) return pos.SqDistance2D(ClosestPointOnLine(a, b, pos));
	return std::min(best, pos.SqDistance2D(ClosestPointOnLine(prev, first, pos)));
}

bool CMobileCAI::KT1PatrolTakes(const CUnit* enemy) const {
	if (KT1::IntelCoverageApi::BodyOf(enemy) != enemy) return false;   // IN2, PARITY:faf-re CUnitPatrolTask.cpp:493-500: a false contact has no body to find
	const float3 at = enemy->GetErrorPos(owner->allyteam, false);
	const float limit = KT1::Core::Orders::PatrolAside(KT1::Orders::PatrolPursuitLimit(KT1::Doors::Now()), KT1::Orders::GuardScanOf(KT1::Doors::Now(), owner->unitDef->id));
	const bool patrols = KT1OnPatrol(commandQue) && (owner->unitDef->canfly || commandQue.front().IsInternalOrder());   // not a ground unit's fight order ahead of one
	if (limit > 0.0f && patrols && KT1RouteSqDist(commandQue, at, commandPos1, commandPos2) > Square(limit)) return false;
	return KT1::Orders::GuardReturnOf(KT1::Doors::Now(), owner->unitDef->id) != 0.0f
		|| !KT1::Core::Orders::ChaseOver(0.0f, 0.0f, owner->pos.distance2D(at), owner->maxRange);
}

bool CMobileCAI::KT1OwnPick(const Command& c) const {
	return tempOrder || c.IsInternalOrder() || KT1TookIt(c);
}

bool CMobileCAI::KT1PastLeash(const float3& guardPoint, const CUnit* target) const {
	return KT1::Core::Orders::ChaseOver(owner->pos.distance(guardPoint), KT1::Orders::GuardReturnOf(KT1::Doors::Now(), owner->unitDef->id),
		owner->pos.distance2D(target->GetErrorPos(owner->allyteam, false)), owner->maxRange);
}

// PARITY:faf-re CAcquireTargetTask.cpp:231-256, 449-451: the leash runs from the guarded unit where it is now, else from where the
// target was taken (CUnitPatrolTask.cpp:856), by distance alone. DESIGN: an aircraft's only on a patrol, as before
bool CMobileCAI::KT1ChaseOver(const Command& c, bool& onPatrol) const {
	const bool flies = owner->unitDef->canfly;
	const Command* errand = flies ? nullptr : KT1Errand(commandQue);
	const bool own = flies ? (tempOrder || c.IsInternalOrder()) : KT1OwnPick(c);
	onPatrol = own && orderTarget != nullptr && (errand != nullptr || KT1OnPatrol(commandQue))
		&& KT1::Orders::GuardReturnOf(KT1::Doors::Now(), owner->unitDef->id) >= 0.0f;
	if (!onPatrol || inCommand != CMD_ATTACK)
		return false;
	const bool guards = errand != nullptr && errand->GetID() == CMD_GUARD && errand->GetNumParams() == 1;
	const CUnit* guarded = guards ? unitHandler.GetUnit(errand->GetParam(0)) : nullptr;
	const bool guardsSpot = errand != nullptr && errand->GetID() == KT1::Core::Orders::CUSTOM_GUARD_GROUND && errand->GetNumParams() >= 3;
	return KT1PastLeash(guarded != nullptr ? guarded->pos : guardsSpot ? errand->GetPos(0) : kt1LeftRoute, orderTarget);
}

CR_BIND_DERIVED(CMobileCAI ,CCommandAI , )
CR_REG_METADATA(CMobileCAI, (
	CR_MEMBER(lastBuggerGoalPos),
	CR_MEMBER(lastUserGoal),

	CR_MEMBER(commandPos1),
	CR_MEMBER(commandPos2),
	CR_MEMBER(buggerOffPos),
	CR_MEMBER(kt1LeftRoute),
	CR_MEMBER(kt1LastSpot),
	CR_MEMBER(kt1LastSpotTag),
	CR_MEMBER(kt1LastSpotFalse),

	CR_MEMBER(buggerOffRadius),
	CR_MEMBER(repairBelowHealth),

	CR_MEMBER(tempOrder),
	CR_MEMBER(abortedMove),
	CR_MEMBER(slowGuard),
	CR_MEMBER(moveDir),

	CR_MEMBER(cancelDistance),

	CR_MEMBER(lastCommandFrame),
	CR_MEMBER(lastCloseInTry),
	CR_MEMBER(lastBuggerOffTime),
	CR_MEMBER(buggerOffAttempts),
	CR_MEMBER(lastIdleCheck),

	CR_PREALLOC(GetPreallocContainer)
))

CMobileCAI::CMobileCAI():
	CCommandAI(),

	lastBuggerGoalPos(-XZVector),
	lastUserGoal(ZeroVector),

	buggerOffRadius(0.0f),
	repairBelowHealth(0.0f),

	tempOrder(false),
	slowGuard(false),
	moveDir(gsRNG.NextFloat() > 0.5f)
{}


CMobileCAI::CMobileCAI(CUnit* owner):
	CCommandAI(owner),

	lastBuggerGoalPos(-XZVector),
	lastUserGoal(owner->pos),

	buggerOffRadius(0.0f),
	repairBelowHealth(0.0f),

	tempOrder(false),
	slowGuard(false),
	moveDir(gsRNG.NextFloat() > 0.5f)
{
	CalculateCancelDistance();

	{
		SCommandDescription c;

		c.id   = CMD_LOAD_ONTO;
		c.type = CMDTYPE_ICON_UNIT;

		c.action    = "loadonto";
		c.name      = "Load units";
		c.tooltip   = c.name + ": Sets the unit to load itself onto a transport";
		c.mouseicon = c.name;

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canmove) {
		SCommandDescription c;

		c.id   = CMD_MOVE;
		c.type = CMDTYPE_ICON_FRONT;

		c.action    = "move";
		c.name      = "Move";
		c.tooltip   = c.name + ": Order the unit to move to a position";
		c.mouseicon = c.name;

		c.params.push_back("1000000"); // max distance
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canPatrol) {
		SCommandDescription c;

		c.id   = CMD_PATROL;
		c.type = CMDTYPE_ICON_MAP;

		c.action    = "patrol";
		c.name      = "Patrol";
		c.tooltip   = c.name + ": Order the unit to patrol to one or more waypoints";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canFight) {
		SCommandDescription c;

		c.id   = CMD_FIGHT;
		c.type = CMDTYPE_ICON_FRONT;

		c.action    = "fight";
		c.name      = "Fight";
		c.tooltip   = c.name + ": Order the unit to take action while moving to a position";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canGuard) {
		SCommandDescription c;

		c.id   = CMD_GUARD;
		c.type = CMDTYPE_ICON_UNIT;

		c.action    = "guard";
		c.name      = "Guard";
		c.tooltip   = c.name + ": Order a unit to guard another unit and attack units attacking it";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canfly) {
		{
			SCommandDescription c;

			c.id   = CMD_AUTOREPAIRLEVEL;
			c.type = CMDTYPE_ICON_MODE;

			c.action    = "autorepairlevel";
			c.name      = "Repair level";
			c.tooltip   = c.name + ": Sets at which health level an aircraft will try to find a repair pad";
			c.mouseicon = c.name;

			c.queueing = false;

			c.params.push_back("1");
			c.params.push_back("LandAt 0");
			c.params.push_back("LandAt 30");
			c.params.push_back("LandAt 50");
			c.params.push_back("LandAt 80");
			possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
		}
		{
			SCommandDescription c;

			c.id   = CMD_IDLEMODE;
			c.type = CMDTYPE_ICON_MODE;

			c.action    = "idlemode";
			c.name      = "Land mode";
			c.tooltip   = c.name + ": Sets what aircraft will do on idle";
			c.mouseicon = c.name;

			c.queueing = false;

			c.params.push_back("1");
			c.params.push_back(" Fly ");
			c.params.push_back("Land");
			possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
		}
	}

	if (owner->unitDef->IsTransportUnit()) {
		{
			SCommandDescription c;

			c.id   = CMD_LOAD_UNITS;
			c.type = CMDTYPE_ICON_UNIT_OR_AREA;

			c.action    = "loadunits";
			c.name      = "Load units";
			c.tooltip   = c.name + ": Sets the transport to load a unit or units within an area";
			c.mouseicon = c.name;
			possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
		}
		{
			SCommandDescription c;

			c.id   = CMD_UNLOAD_UNITS;
			c.type = CMDTYPE_ICON_AREA;

			c.action    = "unloadunits";
			c.name      = "Unload units";
			c.tooltip   = c.name + ": Sets the transport to unload units in an area";
			c.mouseicon = c.name;
			possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
		}
	}

	UpdateNonQueueingCommands();
}

CMobileCAI::~CMobileCAI()
{
	SetTransportee(nullptr);
}


void CMobileCAI::GiveCommandReal(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!AllowedCommand(c, fromSynced))
		return;

	if (owner->unitDef->IsAirUnit()) {
		AAirMoveType* airMT = GetAirMoveType(owner);

		if (c.GetID() == CMD_AUTOREPAIRLEVEL) {
			if (c.GetNumParams() == 0)
				return;

			switch ((int) c.GetParam(0)) {
				case 0: { repairBelowHealth = 0.0f; break; }
				case 1: { repairBelowHealth = 0.3f; break; }
				case 2: { repairBelowHealth = 0.5f; break; }
				case 3: { repairBelowHealth = 0.8f; break; }
			}

			for (unsigned int n = 0; n < possibleCommands.size(); n++) {
				if (possibleCommands[n]->id != CMD_AUTOREPAIRLEVEL)
					continue;

				UpdateCommandDescription(n, c);
				break;
			}

			selectedUnitsHandler.PossibleCommandChange(owner);
			return;
		}

		if (c.GetID() == CMD_IDLEMODE) {
			if (c.GetNumParams() == 0)
				return;

			// toggle between the "land" and "fly" idle-modes
			airMT->autoLand = (int(c.GetParam(0)) == 1);

			if (!airMT->owner->beingBuilt) {
				if (!airMT->autoLand)
					airMT->Takeoff();
				else
					airMT->Land();
			}

			for (unsigned int n = 0; n < possibleCommands.size(); n++) {
				if (possibleCommands[n]->id != CMD_IDLEMODE)
					continue;

				UpdateCommandDescription(n, c);
				break;
			}

			selectedUnitsHandler.PossibleCommandChange(owner);
			return;
		}
	}

	// directly issued queueing commands always cancel temporary (i.e. auto-generated attack) orders
	const bool directCmd = ((c.GetOpts() & SHIFT_KEY) == 0);
	const bool queingCmd = (nonQueingCommands.find(c.GetID()) == nonQueingCommands.end());

	if (directCmd && queingCmd) {
		tempOrder = false;
		abortedMove = false;   // KT1 hook: AbortNav (03-090) -- a direct order replacing the queue drops the pending abort

		SetTransportee(nullptr);
		StopSlowGuard();
	}

	CCommandAI::GiveAllowedCommand(c);
}


void CMobileCAI::SlowUpdate()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (gs->paused) // Commands issued may invoke SlowUpdate when paused
		return;

	if (!commandQue.empty() && commandQue.front().GetTimeOut() < gs->frameNum) {
		StopMoveAndFinishCommand();
		return;
	}

	if (commandQue.empty()) {
		MobileAutoGenerateTarget();

		// the attack order could terminate directly and thus cause a loop
		if (commandQue.empty() || (commandQue.front()).GetID() == CMD_ATTACK)
			return;
	}

	// when slow-guarding, regulate speed through {Start,Stop}SlowGuard
	Execute();
}

/**
* @brief Executes the first command in the commandQue
*/
void CMobileCAI::Execute()
{
	RECOIL_DETAILED_TRACY_ZONE;
	Command& c = commandQue.front();

	// KT1 hook: AbortNav (03-090). A plain move ends; patrol/fight/guard/load-onto
	// keep their order and their executor re-decides next tick. Unload helpers below
	// consume the flag themselves, so the front unload commands keep it.
	if (abortedMove) {
		switch (c.GetID()) {
			case CMD_MOVE: {
				abortedMove = false;
				StopMoveAndFinishCommand();
				return;
			}
			case CMD_PATROL:
			case CMD_FIGHT:
			case CMD_GUARD:
			case CMD_LOAD_ONTO: {
				abortedMove = false;
				StopMove();
				return;
			}
			case CMD_UNLOAD_UNITS:
			case CMD_UNLOAD_UNIT: {
				break;
			}
			default: {
				abortedMove = false;
				break;
			}
		}
	}

	if (KT1::FormationMoves::WaitsForRow(owner))   // KT1 hook (MO2b): a group sets off row by row
		return;

	switch (c.GetID()) {
		case CMD_MOVE:      { ExecuteMove(c);     return; }
		case CMD_PATROL:    { ExecutePatrol(c);   return; }
		case CMD_FIGHT:     { ExecuteFight(c);    return; }
		case CMD_GUARD:     { ExecuteGuard(c);    return; }
		case CMD_LOAD_ONTO: { ExecuteLoadOnto(c); return; }
	}

	if (owner->unitDef->IsTransportUnit()) {
		switch (c.GetID()) {
			case CMD_LOAD_UNITS:   { ExecuteLoadUnits(c);   return; }
			case CMD_UNLOAD_UNITS: { ExecuteUnloadUnits(c); return; }
			case CMD_UNLOAD_UNIT:  { ExecuteUnloadUnit(c);  return; }
		}
	}

	CCommandAI::SlowUpdate();
}

/**
* @brief executes the move command
*/
void CMobileCAI::ExecuteMove(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const AMoveType* moveType = owner->moveType;

	// KT1 hook: IN2, the drive to a gone target's last spot
	if (c.GetKT1After() == KT1::Core::Orders::DRIVES_ON && (commandQue.size() > 1 || KT1Reaches(c.GetPos(0)))) {
		StopMoveAndFinishCommand();
		return;
	}

	const float3& cmdPos = c.GetPos(0);
	const float3& ownPos = owner->pos;

	const float sqGoalDist = cmdPos.SqDistance2D(ownPos);

	// KT1 hook (FRM-006 R10): in its place at the end of a leg, it waits for its formation; the move under way goes on to its stop
	if (KT1::FormationMoves::WaitsForFormation(owner))
		return;
	// KT1 hook (FRM-006 R9): its group is in formation at the goal: the move is over, also a little short of its own place
	if (KT1::FormationMoves::EndsWithFormation(owner)) {
		if (!HasMoreMoveCommands())
			StopMove();
		FinishCommand();
		return;
	}

	// this check is important to process failed orders properly
	// NB: only works if the *non-extended* goal radius is passed
	if (!moveType->IsMovingTowards(cmdPos, moveType->GetGoalRadius(0.0f), false))
		SetGoal(cmdPos, ownPos);

	// compare against the moveType's own (possibly extended)
	// goal radius to determine if we can finish the command
	// (KT1 hook: one that drives on through its point says itself when it is there; this looks only every half second)
	// (KT1 hook: beside a goal another unit stands on it goes on steering for it, MO2a)
	if ((sqGoalDist < Square(moveType->GetGoalRadius(1.0f)) && !moveType->DrivesThrough() && !moveType->PressesAtTaken()) || moveType->IsAtGoal()) {
		if (!HasMoreMoveCommands()) {
			if (moveType->BrakesAhead())   // KT1 hook: MOV-003 R2, it comes to rest at the goal, not short of it
				return;
			StopMove();
		}

		FinishCommand();
		return;
	}

	if (moveType->progressState == AMoveType::Failed) {
		const KT1::Core::Orders::FailedMove failed(c.GetTag()); // KT1 hook: PTH-002 R11, no waypoint step to a point it could not reach
		StopMoveAndFinishCommand();
		return;
	}

	// KT1 (DS-000004). PARITY: faf-re unit/tasks/CUnitMoveTask.cpp:496-546: only the navigator's arrival or failure ends a move, whatever is
	// queued behind it. The engine ended one with more moves queued within cancelDistance (32 to 45 elmos) of its point
}

void CMobileCAI::ExecuteLoadOnto(Command& c) {
	CUnit* transport = unitHandler.GetUnit(c.GetParam(0));

	if (transport == nullptr) {
		StopMoveAndFinishCommand();
		return;
	}

	// KT1 hook MO10: a queued load waits for all its riders, and for a transport that is still full; the pickup rule moves them
	switch (KT1::PickupApi::OntoAtFront(owner->id, transport->id)) {
		case KT1::Core::Pickup::OntoFront::Stand: { if (owner->GetTransporter() == nullptr) StopMove(); return; }
		case KT1::Core::Pickup::OntoFront::Leave: { return; }
		case KT1::Core::Pickup::OntoFront::Engine: break;
	}

	// prevent <owner> from chasing after full transports, etc
	if (!transport->CanTransport(owner)) {
		StopMoveAndFinishCommand();
		return;
	}

	if (inCommand == CMD_STOP) {
		inCommand = CMD_LOAD_UNITS;
		// order transport to load <owner> before resuming its own queue
		transport->commandAI->commandQue.push_front(Command(CMD_LOAD_UNITS, INTERNAL_ORDER | SHIFT_KEY, owner->id));
	}

	if (owner->GetTransporter() == transport) {
		// owner already loaded; <c> should still be in front of queue
		assert(!commandQue.empty());
		StopMoveAndFinishCommand();
		return;
	}

	// owner not loaded yet, stand still or move closer
	if ((owner->pos - transport->pos).SqLength2D() < cancelDistance) {
		StopMove();
	} else {
		SetGoal(transport->pos, owner->pos);
	}
}

/**
* @brief Executes the Patrol command c
*/
void CMobileCAI::ExecutePatrol(Command& c)
{
	assert(owner->unitDef->canPatrol);
	if (c.GetNumParams() < 3) {
		LOG_L(L_ERROR, "[MobileCAI::%s][f=%d][id=%d][#c.params=%d min=3]", __func__, gs->frameNum, owner->id, c.GetNumParams());
		return;
	}
	if (owner->moveType->PatrolLegWaits())   // KT1 hook: M27P
		return;

	Command temp(CMD_FIGHT, c.GetOpts() | INTERNAL_ORDER, c.GetPos(0));
	temp.SetKT1Works(c.GetTag()); // KT1 hook DS-000042: the drive to this point, which goes to the queue's end

	commandQue.push_back(c);
	commandQue.back().SetTag(c.GetTag()); // KT1 hook: 11-024 a rotated patrol point keeps its tag (its age)
	commandQue.pop_front();
	commandQue.push_front(temp);

	eoh->CommandFinished(*owner, Command(CMD_PATROL));
	ExecuteFight(temp);
}

/**
* @brief Executes the Fight command c
*/
void CMobileCAI::ExecuteFight(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(c.IsInternalOrder() || owner->unitDef->canFight);

	if (c.GetNumParams() == 1 && !owner->weapons.empty()) {
		CWeapon* w = owner->weapons.front();

		if ((orderTarget != nullptr) && !w->Attack(SWeaponTarget(orderTarget, false))) {
			CUnit* newTarget = CGameHelper::GetClosestValidTarget(owner->pos, owner->maxRange, owner->allyteam, this);

			if ((newTarget != nullptr) && w->Attack(SWeaponTarget(newTarget, false))) {
				c.SetParam(0, newTarget->id);

				inCommand = CMD_STOP;
			}
		}

		ExecuteAttack(c);
		return;
	}

	if (tempOrder) {
		inCommand = CMD_FIGHT;
		tempOrder = false;
	}
	if (c.GetNumParams() < 3) {
		LOG_L(L_ERROR, "[MobileCAI::%s][f=%d][id=%d][#c.params=%d min=3]", __func__, gs->frameNum, owner->id, c.GetNumParams());
		return;
	}
	if (c.GetNumParams() >= 6) {
		if (inCommand == CMD_STOP)
			commandPos1 = c.GetPos(3);

	} else {
		// Some hackery to make sure the line (commandPos1,commandPos2) is NOT
		// rotated (only shortened) if we reach this because the previous return
		// fight command finished by the 'if((curPos-pos).SqLength2D()<(64*64))'
		// condition, but is actually updated correctly if you click somewhere
		// outside the area close to the line (for a new command).
		commandPos1 = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);
		// ORD-004 R8: after a diversion the unit can be far from the route.
		// Re-anchoring a resumed patrol leg at that position lets it leave
		// again immediately, even when it just reached the return limit.
		// FinishCommand resets inCommand even though the queued leg keeps its endpoint.
		const bool resumingPatrol = c.IsInternalOrder() && c.GetPos(0) == commandPos2 && KT1OnPatrol(commandQue);
		if (!resumingPatrol && (owner->pos - commandPos1).SqLength2D() > (96 * 96)) {
			commandPos1 = owner->pos;
		}
	}

	float3 cmdPos = c.GetPos(0);

	if (inCommand == CMD_STOP) {
		inCommand = CMD_FIGHT;
		commandPos2 = cmdPos;
		lastUserGoal = commandPos2;
	}
	if (c.GetNumParams() >= 6)
		cmdPos = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

	// KT1 hook: port 11-129, an unarmed escort on attack-move waits while an enemy is near, so it does not drive ahead of the army;
	// a guard order is no fight order, so a guarding escort keeps following
	const auto halt = owner->unitDef->customParams.find("spc_escort_halt");
	if (halt != owner->unitDef->customParams.end() && owner->weapons.empty() &&
		CGameHelper::GetClosestEnemyUnit(nullptr, owner->pos, std::atof(halt->second.c_str()), owner->allyteam) != nullptr) {
		StopMove();
		return;
	}

	if (owner->unitDef->canAttack && owner->fireState >= FIRESTATE_FIREATWILL && !owner->weapons.empty()) {
		const float3 curPosOnLine = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

		const float leashRadius = 100.0f * owner->moveState * owner->moveState;
		const float searchRadius = owner->maxRange + leashRadius;

		// KT1 hook: RR-9 a patrol looks round the unit itself, as far as its own scan radius (the original GuardScanRadius)
		const float kt1Scan = KT1OnPatrol(commandQue) ? KT1::Orders::GuardScanOf(KT1::Doors::Now(), owner->unitDef->id) : 0.0f;
		const bool kt1Patrol = c.IsInternalOrder() && KT1OnPatrol(commandQue);
		CUnit* enemy = CGameHelper::GetClosestValidTarget(kt1Scan > 0.0f ? owner->pos : curPosOnLine, kt1Scan > 0.0f ? kt1Scan : searchRadius, owner->allyteam, this, true);   // RR-21: one that never chases leaves what is out of reach

		// ORD-004-Q: ending the diversion alone is insufficient. The same
		// update can start it again before the unit takes a step home.
		// Bound new detours by the actual patrol loop on the way back too.
		if (enemy != nullptr && kt1Patrol) {
			const float limit = KT1::Orders::PatrolPursuitLimit(KT1::Doors::Now());
			if (limit > 0.0f && KT1RouteSqDist(commandQue, owner->pos, commandPos1, commandPos2) > Square(limit))
				enemy = nullptr;
		}

		if (enemy != nullptr) {
			// KT1 hook: ORD-004 v6 R8, a patrolling unit goes on to its next patrol point after the fight
			if (!(KT1::Orders::PatrolGoesOn(KT1::Doors::Now()) && KT1OnPatrol(commandQue)))
				PushOrUpdateReturnFight();

			// make the attack-command inherit <c>'s options
			// NOTE: see AirCAI::ExecuteFight why we do not set INTERNAL_ORDER
			commandQue.push_front(Command(CMD_ATTACK, c.GetOpts(), enemy->id));

			inCommand = CMD_STOP;
			tempOrder = true;

			if (lastCommandFrame == gs->frameNum)
				return;

			lastCommandFrame = gs->frameNum;
			SlowUpdate();
			return;
		}
	}

	// KT1 hook: ORD-004 v7 R12, R14: a patrolling unit standing after a fight within reach of the point it was approaching goes
	// straight on to the next point from where it stands. DESIGN: "after a fight" is a shot in the last 2 s, the reach is the
	// unit's weapon range (the reference tanks went on 2 to 6 short of the point, the frigates from where they fired)
	if (c.IsInternalOrder() && KT1::Orders::PatrolGoesOn(KT1::Doors::Now()) && KT1OnPatrol(commandQue) && !KT1::FormationMoves::KeepsLeg(owner)
			&& owner->lastFireWeapon > 0 && gs->frameNum - owner->lastFireWeapon <= 2 * GAME_SPEED
			&& owner->speed.SqLength2D() < KT1::Core::PerStep::SpeedSq(0.01f, GAME_SPEED) && owner->pos.SqDistance2D(c.GetPos(0)) <= Square(owner->maxRange)) {
		StopMoveAndFinishCommand();
		return;
	}

	ExecuteMove(c);
}

bool CMobileCAI::IsValidTarget(const CUnit* enemy, CWeapon* weapon) const {
	RECOIL_DETAILED_TRACY_ZONE;
	if (enemy == nullptr)
		return false;

	if (enemy == owner)
		return false;

	const CUnit* body = KT1::IntelCoverageApi::BodyOf(enemy);   // KT1 hook: IN2, a false contact goes by its jammer
	if (owner->unitDef->noChaseCategory & body->category)
		return false;

	// KT1 hook: SP6b, a walking bomb takes no enemy of its own: the attack a fight or a guard put in front would arm it
	if (!KT1::Core::Lifecycle::TakesEnemies(owner->unitDef->canKamikaze, false))
		return false;

	// don't _auto_ chase neutrals
	if (body->IsNeutral())
		return false;

	// test if given weapon belonging to owner can target
	// the enemy unit; indicates an auto-targeting context
	if (weapon != nullptr)
		return (weapon->TestTarget(enemy->pos, {enemy}) && (owner->moveState != MOVESTATE_HOLDPOS || weapon->TryTargetRotate(enemy, false, false)));

	// test if any of owner's weapons can target the enemy unit
	if (owner->weapons.empty())
		return false;

	for (CWeapon* w: owner->weapons) {
		if (w->TestTarget(enemy->pos, SWeaponTarget(enemy)) && (owner->moveState != MOVESTATE_HOLDPOS || w->TryTargetRotate(enemy, false, false)))
			return true;
	}

	return false;
}

/**
* @brief Executes the guard command c
*/
void CMobileCAI::ExecuteGuard(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canGuard);
	assert(c.GetNumParams() != 0);

	const CUnit* guardee = unitHandler.GetUnit(c.GetParam(0));

	if (guardee == nullptr) {
		StopMoveAndFinishCommand();
		return;
	}
	if (UpdateTargetLostTimer(guardee->id) == 0) {
		StopMoveAndFinishCommand();
		return;
	}
	// KT1 hook: KT1-NEXT-1317, the guard ends when the guarded unit is loaded into a transport, as in the original
	if (KT1::Core::Orders::GuardEndsAboard(guardee->GetTransporter() != nullptr, guardee->beingBuilt)) {
		StopMoveAndFinishCommand();
		return;
	}
	// KT1 hook: UI-GAP-024 R6, a ferry marker's guard stands where the orders rule puts it round the marker; the engine's own
	// guard walk would draw every guard to the same ring and they push each other for good
	if (KT1::Orders::IsFerryMarker(KT1::Doors::Now(), guardee->id)) {
		StopMove();
		NonMoving();
		return;
	}

	// KT1 hook: ORD-005 v5 R8, R9, a guard with a slot stands where the orders rule walks it; the engine's own
	// guard walk set a second goal beside the guarded unit and the guard circled between the two at full speed (trace
	// L17643), and a group guard's retaliation attack drove it out of the escort to chase (R9: none leaves to chase; a guard
	// still fires at what is in range from its place)
	const bool kt1Slot = KT1::Orders::HasGuardRing(KT1::Doors::Now(), owner->id, guardee->id)
		|| KT1::Orders::KeepsGuardSpot(KT1::Doors::Now(), owner->id);   // an engineer that is at work on a product of its own
	const auto kt1Stand = [&] {
		if (guardee->speed.w < INV_GAME_SPEED)
			StopMove();   // a goal the engine's guard walk set before the place came is dropped
		NonMoving();
	};
	if (kt1Slot && KT1::Orders::GuardsInGroup(KT1::Doors::Now(), owner->id, guardee->id)) {
		kt1Stand();
		return;
	}

	constexpr int retaliationTimeout = KT1::Core::Rate::Of30(40, GAME_SPEED);
	const bool pushAttackCommand =
		owner->unitDef->canAttack &&
		owner->fireState > FIRESTATE_HOLDFIRE &&   // KT1 hook: OR7, on hold fire a guard takes no enemy
		(guardee->lastAttackFrame + retaliationTimeout > gs->frameNum) &&
		IsValidTarget(guardee->lastAttacker, nullptr) &&
		(owner->unitDef->canfly || !KT1PastLeash(guardee->pos, guardee->lastAttacker)) &&   // KT1 hook: IN2, past its leash it takes none
		!KT1::Orders::GuardWalksBack(KT1::Doors::Now(), owner->id, guardee->id);   // KT1 hook: IN2, back beside its charge first

	if (pushAttackCommand) {
		commandQue.push_front(Command(CMD_ATTACK, c.GetOpts(), guardee->lastAttacker->id));
		KT1Takes(commandQue.front());   // KT1 hook: IN2, the guard's own pick

		StopSlowGuard();
		SlowUpdate();
		return;
	}
	if (kt1Slot) {
		kt1Stand();
		return;
	}

	constexpr float epsilonish = 1.0f * INV_GAME_SPEED;
	const float sqrRecalculateThreshold = modInfo.guardRecalculateThreshold;
	const float sqrStoppedProximityGoal = modInfo.guardStoppedProximityGoal;
	const float stoppedExtraDistanceOffset = modInfo.guardStoppedExtraDistance;
	const float sqrMovingProximityGoal = modInfo.guardMovingProximityGoal;
	const float movingIntervalMultiplier = modInfo.guardMovingIntervalMultiplier;
	const float maxTimeToIntercept = modInfo.guardInterceptionLimit;

	float3 goalPos = owner->pos;
	float3 deltaPos = guardee->pos - owner->pos;
	const float sqrGuardDistance = deltaPos.SqLength2D();

	auto resetGoalIfNeeded = [&](const float3& newGoalPos) {
		// No idea what exactly this is for, best not to touch until investigated.
		static constexpr float MAGIC_RECALC_CONSTANT = 1 + SQUARE_SIZE * 2;
		if (((owner->moveType->goalPos - newGoalPos).SqLength2D() > sqrRecalculateThreshold) ||
		    (owner->moveType->goalPos - owner->pos).SqLength2D() < Square(owner->moveType->GetMaxSpeed() * GAME_SPEED + MAGIC_RECALC_CONSTANT)) {
			SetGoal(newGoalPos, owner->pos);
		}
	};

	const bool guardeeStopped = guardee->speed.w < epsilonish;
	if (guardeeStopped) {
		const float3 guardeeDirection = deltaPos.SafeNormalize2D();
		const float stoppedDistance = guardee->radius + owner->radius + stoppedExtraDistanceOffset;
		goalPos = guardee->pos - guardeeDirection * stoppedDistance;
		// KT1 hook: OR2a, a guard near its standing charge is not walked away from it
		if (goalPos.SqDistance2D(owner->pos) < sqrStoppedProximityGoal
				|| KT1::Core::Orders::GuardStands(!guardee->immobile, sqrGuardDistance, stoppedDistance)) {
			StopMove();
			NonMoving();
			return;
		}

		resetGoalIfNeeded(goalPos);
		return;
	}

	const bool inGuardingRange = sqrGuardDistance < sqrMovingProximityGoal;
	if (inGuardingRange) {
		StartSlowGuard(guardee->speed.w);
		goalPos = owner->pos + guardee->speed * movingIntervalMultiplier * GAME_SPEED;
	} else { // If we are too far away, move towards the predicted position of the guardee
		const float ownerSpeed = owner->speed.w;
		float timeToIntercept = 0.0f;
		if (ownerSpeed > epsilonish) {
			timeToIntercept = math::sqrt(sqrGuardDistance) / ownerSpeed;
		}
		goalPos = guardee->pos + guardee->speed * std::min(timeToIntercept, maxTimeToIntercept);
		StopSlowGuard();
	}

	resetGoalIfNeeded(goalPos);
}


void CMobileCAI::ExecuteStop(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	StopMove();
	return CCommandAI::ExecuteStop(c);
}




// KT1 hook: ORD-003 v3 R13, R16, R18: the stopping distance of a player's attack order on a unit for a ground unit, elmos;
// 0 for the stock approach (an aircraft, an internal or temporary order, or system Orders off)
static float KT1AttackStop(const CUnit* owner, const CUnit* target, const Command& c, bool tempOrder)
{
	if (owner->unitDef->canfly || tempOrder || c.IsInternalOrder())
		return 0.0f;
	const float stop = KT1::Orders::AttackStopDistance(KT1::Doors::Now());
	if (stop <= 0.0f) return stop;
	// 11-130: past the global stop on its torpedo approach, the stock approach to that reach governs; the Api gives it only where the torpedo governs
	const float approach = KT1::AbilitiesApi::ApproachRangeOf(KT1::Doors::Now(), owner->id);
	if (approach > stop) return 0.0f;
	// recheck 04-010: the stop never exceeds the unit's own reach (PARITY: the original stops once the target is in weapon range)
	const float reach = AttackReachOf(owner, target, c.GetID() == CMD_MANUALFIRE);
	return (reach > 0.0f) ? std::min(stop, reach) : stop;
}

void CMobileCAI::ExecuteObjectAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	bool tryTargetRotate  = false;
	bool tryOwnerRotation = false; // if a weapon doesn't swivel to aim we've got to know about it to rotate the owner instead

	CWeapon* rotateWeapon = nullptr;

	float edgeFactor = 0.0f; // percent offset to target center

	const float3 targetMidPosVec = owner->midPos - orderTarget->midPos;
	const float3 targetErrPos = orderTarget->GetErrorPos(owner->allyteam, false);

	const float targetGoalDist = targetErrPos.SqDistance2D(owner->moveType->goalPos);
	// MOV-PAR M-14: re-chase on a fixed drift (was 10 elmos + a fifth of the distance)
	const float targetPosDist = Square(owner->unitDef->canfly? KT1_RECHASE_DRIFT_AIR: KT1_RECHASE_DRIFT);
	const float minPointingDist = std::min(1.0f * owner->losRadius, owner->maxRange * KT1_ATTACK_REACH);

	// FIXME? targetMidPosMaxDist is 3D, but compared with a 2D value
	const float targetMidPosDist2D = targetMidPosVec.Length2D();
	// const float targetMidPosMaxDist = owner->maxRange - (Square(orderTarget->speed.w) / owner->unitDef->maxAcc);

	if (!owner->weapons.empty()) {
		if (!(c.GetOpts() & ALT_KEY) && SkipParalyzeTarget(orderTarget)) {
			StopMoveAndFinishCommand();
			return;
		}
	}

	// tell weapons about the ordered target-unit
	SWeaponTarget orderTgtInfo(orderTarget);
	orderTgtInfo.isUserTarget = (!c.IsInternalOrder());
	orderTgtInfo.isManualFire = (c.GetID() == CMD_MANUALFIRE);

	const short targetHeading = GetHeadingFromVector(-targetMidPosVec.x, -targetMidPosVec.z);
	// ORD-003 v3 R13: the stopping distance of a player's attack order on a unit by a ground unit; 0: M-14 governs
	const float kt1Ring = KT1AttackStop(owner, orderTarget, c, tempOrder);

	// MOV-PAR M-14: inside a weapon's minimum range, back off until it can fire (not on hold position, not an idle unit's own attack)
	if (float3 kt1Goal; !KT1IdleAttack(tempOrder, commandQue) && KT1BackOffGoal(owner, targetMidPosVec, orderTgtInfo, kt1Goal)) {
		SetGoal(kt1Goal, owner->pos, SQUARE_SIZE);
		owner->AttackUnit(orderTgtInfo.unit, orderTgtInfo.isUserTarget, orderTgtInfo.isManualFire);
		return;
	}

	// MOV-PAR M-14: closing on a still target, a ground unit brakes in time to stop at about max range
	if (const auto* gmt = dynamic_cast<const CSupComGroundMoveType*>(owner->moveType); gmt != nullptr && kt1Ring <= 0.0f && owner->moveState != MOVESTATE_HOLDPOS
	    && !owner->unitDef->stopToAttack && orderTarget->speed.SqLength2D() < KT1::Core::PerStep::SpeedSq(0.01f, GAME_SPEED) && owner->speed.w > KT1::Core::PerStep::Speed(0.01f, GAME_SPEED)) {
		const float stopAt = KT1GroundStopAt(owner, orderTarget, KT1_STOP_REACH, orderTgtInfo.isManualFire);
		// this runs once a slow update: look one update of travel ahead, or the stop falls up to that much inside (L17729)
		const float nextTravel = owner->speed.w * UNIT_SLOWUPDATE_RATE;
		if (targetMidPosDist2D > stopAt * 0.9f && targetMidPosDist2D - gmt->BrakingDistance() - nextTravel <= stopAt) {
			StopMove();
			owner->AttackUnit(orderTgtInfo.unit, orderTgtInfo.isUserTarget, orderTgtInfo.isManualFire);
			return;
		}
	}

	assert(c.GetID() != CMD_MANUALFIRE || (!owner->weapons.empty() && owner->unitDef->canManualFire));

	// KT1 hook: N45, the unit stops for the weapon that sets the reach; the others in use fire on the way
	const CWeapon* const kt1Setter = AttackWeaponOf(owner, orderTarget, orderTgtInfo.isManualFire);
	const float kt1Reach = AttackReachOf(owner, orderTarget, orderTgtInfo.isManualFire);
	const bool kt1MayMove = owner->moveState != MOVESTATE_HOLDPOS && !KT1IdleAttack(tempOrder, commandQue);

	for (CWeapon* w: owner->weapons) {
		if (c.GetID() == CMD_MANUALFIRE && !w->weaponDef->manualfire)
			continue;
		if (w->kt1Off || !w->Kt1ModeOn()) {   // it never fires; as the setter it only holds the unit at its reach
			tryTargetRotate |= (w == kt1Setter && targetMidPosDist2D <= kt1Reach);
			if (tryTargetRotate && rotateWeapon == nullptr) rotateWeapon = w;
			continue;
		}

		const bool has = w->TryTargetRotate(orderTgtInfo.unit, orderTgtInfo.isUserTarget, orderTgtInfo.isManualFire);

		if (rotateWeapon == nullptr)
			edgeFactor = math::fabs(w->weaponDef->targetBorder);

		if (has) {
			if (rotateWeapon == nullptr || w == kt1Setter)
				rotateWeapon = w;
			// (its own test, not the plain distance, which the target's size and height go into; attack_reach is a distance)
			const bool setterHas = (w == kt1Setter && (kt1Reach >= w->range || targetMidPosDist2D <= kt1Reach));
			if (KT1::Core::Orders::StopsToFire(setterHas, true, kt1Setter != nullptr, kt1MayMove)) {
				tryTargetRotate = true;
				rotateWeapon = w;
				edgeFactor = math::fabs(w->weaponDef->targetBorder);
				break;
			}
			continue;
		}

		tryOwnerRotation |= w->WantOwnerRotation();
	}
	if (!tryTargetRotate && rotateWeapon != nullptr)
		owner->AttackUnit(orderTgtInfo.unit, orderTgtInfo.isUserTarget, orderTgtInfo.isManualFire);

	// if w->AttackUnit() returned true then we are already
	// in range with our biggest (?) weapon, so stop moving
	// also make sure that we're not locked in close-in/in-range state
	// loop due to rotates invoked by in-range or out-of-range states
	if (tryTargetRotate) {
		const bool canChaseTarget = (!owner->unitDef->stopToAttack) && (owner->moveState != MOVESTATE_HOLDPOS) && !KT1IdleAttack(tempOrder, commandQue);
		// KT1 hook: IN2, PARITY:faf-re CUnitAttackTargetTask.cpp:1339-1343: in reach of a target it took by itself a unit stands
		const bool targetBehind = (targetMidPosVec.dot(orderTarget->speed) < 0.0f) && (owner->unitDef->canfly || !KT1OwnPick(c));

		// TryTargetHeading has no side effects, so it is only run when its result is used
		if (canChaseTarget && targetBehind && !owner->unitDef->IsHoveringAirUnit() && rotateWeapon->TryTargetHeading(targetHeading, orderTgtInfo)) {
			// MOV-PAR M-14: after the target itself, no lead (was 80 frames, about 2.7 s, ahead of it)
			// (ORD-003 v3 R18: a player's order on the stop ring keeps the stock lead; its ring test re-aims it)
			SetGoal((kt1Ring > 0.0f)? (owner->pos + (orderTarget->speed * KT1::Core::PerStep::Ahead(80.0f, GAME_SPEED))): orderTarget->pos, owner->pos, SQUARE_SIZE, orderTarget->speed.w * 1.1f);
		} else if (canChaseTarget && kt1Ring <= 0.0f && !owner->unitDef->canfly && owner->moveType->progressState == AMoveType::Active
		        && KT1CloseInGoal(owner, orderTarget, targetErrPos, 0.0f, orderTgtInfo.isManualFire).SqDistance2D(owner->moveType->goalPos) <= targetPosDist
		        && owner->pos.SqDistance2D(owner->moveType->goalPos) > Square(0.49f * SQUARE_SIZE)) {
			// MOV-PAR M-14: in reach but short of the close-in goal: keep going, so the arrival brakes it at about max range
		} else {
			StopMove();

			if (gs->frameNum > (lastCloseInTry + MAX_CLOSE_IN_RETRY_TICKS))
				owner->moveType->KeepPointingTo(orderTarget->midPos, minPointingDist, true);
		}

		owner->AttackUnit(orderTgtInfo.unit, orderTgtInfo.isUserTarget, orderTgtInfo.isManualFire);
		return;
	}

	// if we are on hold-position in a *temporary* order, then none of the
	// close-in code below should run, and the attack command is cancelled
	// (units executing an *area* fight-command and set to hold-pos should
	// not chase any automatically assigned targets since that would allow
	// them to be baited)
	// MOV-PAR M-9 (parity plan 3): an idle unit's own attack never moves it to engage either: out of reach, it ends
	if (tempOrder && (owner->moveState == MOVESTATE_HOLDPOS || KT1IdleAttack(tempOrder, commandQue))) {
		StopMoveAndFinishCommand();
		return;
	}

	// KT1 DS-000083: a unit stops by a weapon that can take the target on its layer now, so a gunship whose lasers outrange its
	// torpedoes comes on to torpedo range of a dived submarine
	const float closeReach = kt1Reach;

	// target is probably close enough
	if (targetMidPosDist2D < (closeReach * ((kt1Ring > 0.0f)? 0.9f: KT1_ATTACK_REACH))) {
		if (owner->unitDef->IsHoveringAirUnit() || (targetMidPosVec.SqLength2D() < 1024) || tryOwnerRotation) {
			StopMove();
			owner->moveType->KeepPointingTo(orderTarget->midPos, minPointingDist, true);
			return;
		}

		// move sideways (i.e. strafe) to get a shot
		// note that the close-enough assumption is flawed:
		// unit may be aiming or otherwise unable to shoot
		if (owner->unitDef->strafeToAttack) {
			const int dirSign = Sign(int(moveDir ^= (owner->moveType->progressState == AMoveType::Failed)));

			constexpr float sin = 0.6f;
			constexpr float cos = 0.8f;

			float3 goalDiff;
			goalDiff.x = targetMidPosVec.dot(float3(cos          , 0.0f, -sin * dirSign));
			goalDiff.z = targetMidPosVec.dot(float3(sin * dirSign, 0.0f,  cos          ));
			goalDiff *= (targetMidPosDist2D < (owner->maxRange * 0.3f)) ? 1.0f / cos : cos;
			goalDiff += orderTarget->pos;

			SetGoal(goalDiff, owner->pos);
		}

		return;
	}

	// not a temporary order or not on hold-position; close in on target more
	assert(!tempOrder || owner->moveState != MOVESTATE_HOLDPOS);

	// MOV-PAR M-14 with ORD-003 v3 R13, R18: a player's attack order on a unit by a ground unit heads for the stopping
	// distance, so the group rests there in an arc, and aims again only once the target has moved a cell off that ring (the
	// stock slack, about 5 MU, left units resting out of range after a chase, Q; and not once the unit stands at the ring, as
	// the rear units pulled up beside the front ones). Every other attack (internal, temporary: idle, fight, patrol) closes in
	// to about max range (M-14); aircraft, as before, to the target's edge.
	const float edgeDist = CalcTargetRadius(orderTarget, orderTarget->radius, edgeFactor * 0.8f);
	float3 closeGoal;
	bool goalStale;
	if (kt1Ring > 0.0f) {
		closeGoal = targetErrPos - (targetErrPos - owner->pos).Normalize() * std::max(kt1Ring, edgeDist);
		goalStale = (math::fabs(math::sqrt(targetGoalDist) - kt1Ring) > SQUARE_SIZE && orderTarget->pos.distance2D(owner->pos) > kt1Ring + SQUARE_SIZE);
	} else if (owner->unitDef->canfly) {
		closeGoal = targetErrPos - (targetErrPos - owner->pos).Normalize() * edgeDist;
		goalStale = (targetGoalDist > targetPosDist);
	} else {
		closeGoal = KT1CloseInGoal(owner, orderTarget, targetErrPos, edgeDist, orderTgtInfo.isManualFire);
		// KT1 PARITY:faf-re CUnitAttackTargetTask: out of reach the attacker moves again at once (ORD-004-K). The drift the goal is
		// let fall behind is no more than the way still to it: a goal within its radius moves nobody, though the state stays Active
		const float slack = std::min(targetPosDist, std::max(Square(float(SQUARE_SIZE)), owner->pos.SqDistance2D(owner->moveType->goalPos)));
		goalStale = owner->moveType->progressState == AMoveType::Done || closeGoal.SqDistance2D(owner->moveType->goalPos) > slack;
	}

	if (goalStale) {
		// if the target is outside LOS, this goes to its approximate position (errPos != pos)
		// otherwise it will move us to the exact target position which should fix issues with
		// low-range (mainly melee) weapons
		SetGoal(closeGoal, owner->pos);
		if (lastCloseInTry < (gs->frameNum + MAX_CLOSE_IN_RETRY_TICKS)) {
			if (tryOwnerRotation)
				owner->moveType->KeepPointingTo(orderTarget->midPos, minPointingDist, true);

			lastCloseInTry = gs->frameNum;
		}
	}
}

// KT1 PARITY:MOVE-ATK-1: a weapon that has fired its 3 tries at the point gives way to the next queued order
bool CMobileCAI::KT1GroundTriesDone(const Command& c) const
{
	if (c.GetKT1After() != 0)   // IN2: a structure's ghost, not a point on the ground
		return false;
	const float3 p = c.GetPos(0);
	const CWeapon* w = KT1GroundWeapon(p);   // OR4a: one weapon counts
	const int shots = (w != nullptr) ? KT1::Core::Orders::GroundShotsAt(w->kt1GroundShots, w->kt1GroundX, w->kt1GroundZ, p.x, p.z) : 0;
	return KT1::Core::Orders::GroundAttackGivesWay(shots, KT1::Core::Orders::GROUND_TRIES, commandQue.size() > 1);
}

// KT1 hook IN2: the attack on this unit, the player's or the unit's own on its way, goes on without a contact, for the order and for the guns (CWeapon::TestTarget)
bool CMobileCAI::KT1FollowsLost(const CUnit* target) const
{
	if (target == nullptr || commandQue.empty())
		return false;
	const Command& c = commandQue.front();
	const bool mobile = !owner->unitDef->IsImmobileUnit(), flies = owner->unitDef->canfly;
	const bool isFalse = KT1::IntelCoverageApi::BodyOf(target) != target;   // a jammer's false contact goes with its jammer
	const bool held = !isFalse || KT1::IntelCoverageApi::OrderHolds(target);
	if (c.GetID() == KT1::Core::Orders::CUSTOM_AMOVE)   // no attack order: system AMove holds the target, and its leash
		return held && KT1::Core::Orders::FollowsLostContact(mobile, flies, true, KT1::AMove::Fights(owner->id, c.GetTag(), target->id));
	if ((c.GetID() != CMD_ATTACK && c.GetID() != CMD_MANUALFIRE) || c.GetNumParams() != 1 || int(c.GetParam(0)) != target->id)
		return false;
	if (isFalse)
		return KT1::Core::Orders::FollowsFalse(held, mobile, flies, KT1OwnPick(c));
	const bool leashed = KT1Errand(commandQue) != nullptr && KT1::Orders::GuardReturnOf(KT1::Doors::Now(), owner->unitDef->id) >= 0.0f;
	return KT1::Core::Orders::FollowsLostContact(mobile, flies, KT1OwnPick(c), leashed);
}

bool CMobileCAI::KT1Reaches(const float3& spot) const
{
	const float sqDist = owner->pos.SqDistance2D(spot);
	for (const CWeapon* w: owner->weapons) {
		if (!w->kt1Off && w->Kt1ModeOn() && w->weaponDef->interceptor == 0 && sqDist <= Square(w->range))
			return true;
	}
	return false;
}

// KT1 hook IN2: the front order is the player's attack on a target that is gone, or the unit's own on a false contact that is
bool CMobileCAI::KT1DriveOn()
{
	const Command& c = commandQue.front();
	const bool wasFalse = kt1LastSpotFalse && c.GetTag() == kt1LastSpotTag;
	if (c.GetID() != CMD_ATTACK || !KT1::Core::Orders::MayDriveOn(KT1OwnPick(c), wasFalse) || owner->moveState == MOVESTATE_HOLDPOS)
		return false;
	const bool ghost = (c.GetKT1After() > 0);
	if (!ghost && (c.GetNumParams() != 1 || c.GetTag() != kt1LastSpotTag))
		return false;
	const float3 spot = ghost ? c.GetPos(0) : kt1LastSpot;
	const auto classes = owner->unitDef->customParams.find("target_classes");
	const bool directFire = (classes != owner->unitDef->customParams.end() && KT1::Core::Orders::HasClass(classes->second, "assault"));
	if (!KT1::Core::Orders::DrivesOn(!owner->unitDef->IsImmobileUnit() && !owner->unitDef->canfly, directFire, commandQue.size() > 1, KT1Reaches(spot)))
		return false;
	Command drive(CMD_MOVE, INTERNAL_ORDER, spot);
	drive.SetKT1After(KT1::Core::Orders::DRIVES_ON);
	commandQue.push_back(drive);
	return true;
}

void CMobileCAI::ExecuteGroundAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float3 attackPos = c.GetPos(0);
	const float3 attackVec = attackPos - owner->pos;
	const short  attackHeading = GetHeadingFromVector(attackVec.x, attackVec.z);
	const SWeaponTarget attackTgtInfo(attackPos, !c.IsInternalOrder());

	if (c.GetID() == CMD_MANUALFIRE) {
		assert(owner->unitDef->canManualFire);

		if (owner->AttackGround(attackTgtInfo.groundPos, attackTgtInfo.isUserTarget, true)) {
			// StopMoveAndKeepPointing calls StopMove before KeepPointingTo
			// but we want to call it *after* KeepPointingTo to prevent 4131
			owner->moveType->KeepPointingTo(attackPos, owner->maxRange * KT1_ATTACK_REACH, true);
			StopMove();
		}

		return;
	}

	// KT1 hook: OR1b2, PARITY:faf-re CUnitAttackTargetTask.cpp:878-885: too near the point for every weapon that could take
	// it, the unit backs off first; before, it stood there and every shot was held back
	if (float3 kt1Goal; KT1BackOffGoal(owner, attackVec * -1.0f, attackTgtInfo, kt1Goal)) {
		SetGoal(kt1Goal, owner->pos, SQUARE_SIZE);
		owner->AttackGround(attackTgtInfo.groundPos, attackTgtInfo.isUserTarget, false);
		return;
	}

	// KT1 hook: N45, as for a unit: the first weapon that can fire at the ground sets where the attacker stops
	const CWeapon* const kt1Setter = KT1GroundWeapon(attackPos);
	const float kt1Reach = (kt1Setter != nullptr) ? kt1Setter->range : owner->maxRange;
	bool kt1Fires = false;   // KT1 hook: a gun that reaches farther fires on the way and has tries left

	for (CWeapon* w: owner->weapons) {
		if (w->kt1Off || !w->Kt1ModeOn())
			continue;
		// NOTE:
		//   we call TryTargetHeading which is less restrictive than TryTarget
		//   (eg. the former succeeds even if the unit has not already aligned
		//   itself with <attackVec>)
		if (!w->TryTargetHeading(attackHeading, attackTgtInfo))
			continue;
		if (kt1Setter != nullptr && w != kt1Setter && owner->moveState != MOVESTATE_HOLDPOS) {
			const bool takes = owner->AttackGround(attackTgtInfo.groundPos, attackTgtInfo.isUserTarget, false);
			kt1Fires |= takes && KT1::Core::Orders::GroundShotsAt(w->kt1GroundShots, w->kt1GroundX, w->kt1GroundZ, attackPos.x, attackPos.z) < KT1::Core::Orders::GROUND_TRIES;
			continue;
		}

		if (owner->AttackGround(attackTgtInfo.groundPos, attackTgtInfo.isUserTarget, false)) {
			StopMoveAndKeepPointing(attackTgtInfo.groundPos, owner->maxRange * KT1_ATTACK_REACH, true);
			return;
		}

		// for gunships, this pitches the nose down such that
		// TryTargetRotate (which also checks range for itself)
		// has a bigger chance of succeeding
		//
		// hence it must be called as soon as we get in range
		// and may not depend on what TryTargetRotate returns
		// (otherwise we might never get a firing solution)
		owner->moveType->KeepPointingTo(attackTgtInfo.groundPos, owner->maxRange * KT1_ATTACK_REACH, true);
	}

	if (attackVec.SqLength2D() >= Square(kt1Reach * KT1_ATTACK_REACH)) {
		// KT1 hook: a ground unit whose way to the point failed or ended short does not hold up the orders behind this one
		if (owner->moveDef == nullptr || owner->GetTransporter() != nullptr)
			return;
		using KT1::Core::Orders::GroundWay;
		const AMoveType* const mt = owner->moveType;
		switch (KT1::Core::Orders::GroundWayNext(mt->progressState == AMoveType::Active, mt->progressState == AMoveType::Failed,
				mt->IsAtGoalPos(attackPos, SQUARE_SIZE), kt1Fires, commandQue.size() > 1)) {
			case GroundWay::GoOn: break;
			case GroundWay::SetOut: SetGoal(attackPos, owner->pos); break;
			case GroundWay::End: StopMoveAndFinishCommand(); break;
		}
		return;
	}

	owner->AttackGround(attackTgtInfo.groundPos, attackTgtInfo.isUserTarget, false);
	StopMoveAndKeepPointing(attackPos, owner->maxRange * KT1_ATTACK_REACH, true);
}

void CMobileCAI::ExecuteAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canAttack);

	// KT1 hook: port 17-074, a coordinated attack holds its fire and its place until the linked attacks are reached
	if (c.GetID() == CMD_ATTACK && inCommand != CMD_ATTACK && !tempOrder && !c.IsInternalOrder() && KT1::Orders::AttackWaits(owner->id, c.GetTag()))
		return;

	if (KT1GhostOver())   // KT1 hook: IN2
		return;

	// KT1 hook: ORD-004 v6 R8, RR-21, a patrolling unit follows its target up to its own return radius from where it left its
	// route, in place of the move-state leash below
	bool kt1Patrol = false;
	if (KT1ChaseOver(c, kt1Patrol)) {
		owner->DropCurrentAttackTarget();
		StopMoveAndFinishCommand();
		return;
	}
	if (!kt1Patrol && tempOrder && orderTarget != nullptr) {
		// limit how far away we fly based on our movestate
		const float3& closestPos = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

		const float curTargetDist = LinePointDist(closestPos, commandPos2, orderTarget->pos);
		const float maxTargetDist = (owner->moveType->GetManeuverLeash() * owner->moveState + owner->maxRange);

		if (owner->moveState < MOVESTATE_ROAM && curTargetDist > maxTargetDist) {
			StopMoveAndFinishCommand();
			return;
		}
	}

	if (inCommand == CMD_STOP) {
		switch (c.GetNumParams()) {
			case 0: {
			} break;

			case 1: {
				CUnit* targetUnit = unitHandler.GetUnit(c.GetParam(0));

				// check if we have valid target parameter and that we aren't attacking ourselves
				if (targetUnit == nullptr) {
					StopMoveAndFinishCommand();
					return;
				}
				if (targetUnit == owner) {
					StopMoveAndFinishCommand();
					return;
				}
				if (targetUnit->GetTransporter() != nullptr && !modInfo.targetableTransportedUnits) {
					StopMoveAndFinishCommand();
					return;
				}
				if (SkipCrashingTarget(targetUnit)) {
					StopMoveAndFinishCommand();
					return;
				}

				const float3 tgtErrPos = targetUnit->GetErrorPos(owner->allyteam, false);
				const float3 tgtPosDir = (tgtErrPos - owner->pos).Normalize();

				// FIXME: don't call SetGoal() if target is already in range of some weapon?
				// KT1 hook: ORD-003 v3 R13, a ground unit ordered onto a unit heads for the stopping distance, not the target's edge
				const float kt1Stop = KT1AttackStop(owner, targetUnit, c, tempOrder);
				SetGoal(tgtErrPos - tgtPosDir * std::max(kt1Stop, CalcTargetRadius(targetUnit, targetUnit->radius, 1.0f)), owner->pos);
				SetOrderTarget(targetUnit);
				if (tempOrder || c.IsInternalOrder()) KT1Takes(c);   // KT1 hook: IN2, an attack-move's pick is a plain order
				owner->AttackUnit(targetUnit, !c.IsInternalOrder(), c.GetID() == CMD_MANUALFIRE);
				kt1LeftRoute = owner->pos;   // KT1 hook: RR-21

				inCommand = CMD_ATTACK;
			} break;

			case 2: {
			} break;

			default: {
				// user gave force-fire attack command
				SetGoal(c.GetPos(0), owner->pos);

				inCommand = CMD_ATTACK;
			} break;
		}
	}

	// KT1 hook: IN2, where the target is, for when it is gone
	if (orderTarget != nullptr) {
		kt1LastSpot = orderTarget->pos;
		// a false contact stays one for this order: with its jammer dead or silent nothing says so any more
		kt1LastSpotFalse = (kt1LastSpotFalse && c.GetTag() == kt1LastSpotTag) || KT1::IntelCoverageApi::BodyOf(orderTarget) != orderTarget;
		kt1LastSpotTag = c.GetTag();
	}
	if (KT1EndsAtKill())
		return;

	// if our target is dead or we lost it then stop attacking
	// NOTE: unit should actually just continue to target area!
	if (targetDied || (c.GetNumParams() == 1 && !KT1FollowsLost(orderTarget) && UpdateTargetLostTimer(int(c.GetParam(0))) == 0)) {
		if (KT1DriveOn()) {   // KT1 hook: IN2, a false contact whose jammer is lost
			KT1RemoveFront();
			return;
		}
		// cancel keeppointingto
		StopMoveAndFinishCommand();
		return;
	}
	if (SkipCrashingTarget(orderTarget)) {
		owner->DropCurrentAttackTarget();
		StopMoveAndFinishCommand();
		return;
	}


	// KT1 N1 (parity, faf-re CUnitAttackTargetTask: the task ends once the attacker can no longer attack the target, by its
	// weapons' layer caps): an attack on a unit ends when none of the owner's weapons can target it where it is now (a dived sub)
	// (layer only: LOS loss ends the order elsewhere, and TestTarget's other checks can fail for a frame, e.g. at a spawn)
	if (orderTarget != nullptr && !owner->weapons.empty()) {
		bool any = KT1::Orders::GuidesOnto(owner, orderTarget);   // PARITY:UAA0104_unit.bp:428: a guidance system counts as a weapon
		for (const CWeapon* w: owner->weapons) {
			if (w->CanTargetLayer(orderTarget)) { any = true; break; }
		}
		if (!any) {
			owner->DropCurrentAttackTarget();
			StopMoveAndFinishCommand();
			return;
		}
	}

	// user clicked on enemy unit; either stop and attack or turn/move toward it
	if (orderTarget != nullptr) {
		ExecuteObjectAttack(c);
		return;
	}

	// user wants to attack the ground
	if (c.GetNumParams() >= 3) {
		if (KT1GroundTriesDone(c)) { kt1GroundDone = true; StopMoveAndFinishCommand(); return; }   // KT1 PARITY:MOVE-ATK-1
		ExecuteGroundAttack(c);
		return;
	}
}




int CMobileCAI::GetDefaultCmd(const CUnit* pointed, const CFeature*)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (pointed == nullptr)
		return CMD_MOVE;

	if (!teamHandler.Ally(gu->myAllyTeam, pointed->allyteam)) {
		if (owner->unitDef->canAttack)
			return CMD_ATTACK;
		if (owner->CanTransport(pointed))
			return CMD_LOAD_UNITS;

		return CMD_MOVE;
	}

	if (owner->CanTransport(pointed))
		return CMD_LOAD_UNITS;
	if (pointed->CanTransport(owner))
		return CMD_LOAD_ONTO;
	// KT1 hook: UI-GAP-024 v5 R9, a land unit's right-click on its team's ferry marker is the order to use it
	if (!owner->unitDef->canfly && pointed->team == owner->team && KT1::Orders::IsFerryMarker(KT1::Doors::Now(), pointed->id))
		return CMD_LOAD_ONTO;
	if (owner->unitDef->canGuard)
		return CMD_GUARD;

	return CMD_MOVE;
}

void CMobileCAI::SetGoal(const float3& pos, const float3& /*curPos*/, float goalRadius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// check if owner already has a move order to this position with the same radius
	if (owner->moveType->IsMovingTowards(pos, goalRadius, true))
		return;

	// give new move order
	owner->moveType->StartMoving(pos, goalRadius);
}

void CMobileCAI::SetGoal(const float3& pos, const float3& /*curPos*/, float goalRadius, float speed)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// check if owner already has a move order to this position with the same radius
	if (owner->moveType->IsMovingTowards(pos, goalRadius, true))
		return;

	// give new move order
	owner->moveType->StartMoving(pos, goalRadius, speed);
}

bool CMobileCAI::SetFrontMoveCommandPos(const float3& pos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (commandQue.empty())
		return false;
	if ((commandQue.front()).GetID() != CMD_MOVE)
		return false;

	(commandQue.front()).SetPos(0, pos);
	return true;
}

void CMobileCAI::StopMove()
{
	RECOIL_DETAILED_TRACY_ZONE;
	owner->moveType->StopMoving();
}

// KT1 hook: AbortNav (03-090) -- stop the navigator now; the flag tells the next
// Execute/BuilderCAI/unload pass to end (or not re-goal) the move it was serving.
void CMobileCAI::AbortMove(bool dropHere)
{
	if (owner == nullptr || owner->moveType == nullptr)
		return;

	const bool wasMoving = (owner->moveType->progressState == AMoveType::Active);

	StopMove();

	// The automatic unload is requested precisely when a transport has
	// stopped. A completed navigator must still pass it to the executor.
	if (wasMoving || dropHere)
		abortedMove = true;
}

void CMobileCAI::StopMoveAndKeepPointing(const float3& p, const float r, bool b)
{
	RECOIL_DETAILED_TRACY_ZONE;
	StopMove();
	owner->moveType->KeepPointingTo(p, std::max(r, 10.f), b);
}

void CMobileCAI::BuggerOff(const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (radius < 0.0f) {
		// AttachUnit call
		lastBuggerOffTime = gs->frameNum - BUGGER_OFF_TTL;
		return;
	}

	if (buggerOffPos != pos) {
		buggerOffAttempts = 0;
	}

	lastBuggerOffTime = gs->frameNum;

	buggerOffPos = pos;
	buggerOffRadius = radius;
}

void CMobileCAI::NonMoving()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (owner->moveDef == nullptr)
		return;

	if (owner->UsingScriptMoveType())
		return;

	if (lastBuggerOffTime <= (gs->frameNum - BUGGER_OFF_TTL))
		return;

	if (((owner->pos - buggerOffPos) * XZVector).SqLength() >= Square(buggerOffRadius + owner->radius * 1.4f))
		return;

	float3 buggerPos = -OnesVector;
	float3 buggerVec;
	float3 buggerDirection;

	// increase the target distance if continuing to fail to clear
	float targetDistance = buggerOffRadius + owner->radius * (1.0f + 0.4f * buggerOffAttempts);

	MoveTypes::CheckCollisionQuery colliderInfo(owner);
	const bool isSubmersible = (owner->moveDef->isSubmarine ||
								(owner->moveDef->followGround && owner->moveDef->depth > owner->moveDef->height));
	if (!isSubmersible)
		colliderInfo.DisableHeightChecks();

	if (buggerOffAttempts < 4) {
		// head in the opposite direction of the center. since the buggeroff is a circle,
		// this is the shortest distance out. future optimization would be to make rectangular buggerOffs
		buggerVec = buggerOffPos - owner->pos;
		buggerDirection = buggerVec;
		buggerDirection = -(buggerDirection.Normalize2D());
		if (buggerDirection == buggerVec) {
			// unit was directly on top of buggerOffPos, so zero length direction
			buggerDirection = RgtVector;
		}
		// if closest position isn't acceptable, then search rotations for better positions
		constexpr float3 rotation45deg = {0.7071067811865475, 0, 0.7071067811865475};
		for (int i = 0; i < 10; i++) {
			buggerPos = buggerOffPos + buggerDirection * targetDistance;

			// Height affects whether units in water collide or not, so the new y positions need
			// to be considered or else we will get incorrect results.
			if (isSubmersible)
				colliderInfo.UpdateElevationForPos(buggerPos);

			if (owner->moveDef->TestMoveSquare(colliderInfo, buggerPos, buggerVec) && buggerPos.IsInMap()) {
				break;
			}
			if (i == 0) {
				// everything is on a grid anyways, just search 45 degree rotations from nearest axis
				buggerDirection = buggerDirection.snapToAxis();
			} else {
				buggerDirection = buggerDirection.rotate2D(rotation45deg);
			}
		}
	}	else {
		// previous bugger off attempts failed, just try random locations
		for (int i = 0; i < 16 && !buggerPos.IsInMap(); i++) {
			buggerVec = gsRNG.NextVector2D();
			buggerPos = buggerOffPos + buggerVec.Normalize() * (buggerOffRadius + owner->radius * 2.0f);
		}
	}

	Command c(CMD_MOVE, buggerPos);
	c.SetOpts(INTERNAL_ORDER);
	c.SetTimeOut(gs->frameNum + BUGGER_OFF_TTL);
	commandQue.push_front(c);

	buggerOffAttempts++;
}

void CMobileCAI::FinishCommand()
{
	RECOIL_DETAILED_TRACY_ZONE;
	SetTransportee(nullptr);

	if (!commandQue.empty() && !commandQue[0].IsInternalOrder())
		lastUserGoal = owner->pos;

	tempOrder = false;
	if (!commandQue.empty() && KT1::Core::Orders::PickEnds(commandQue[0].GetTag(), kt1PickedTag, owner->unitDef->canfly)) kt1PickedTarget = -1;   // KT1 hook: IN2, only an aircraft attacks its pick again
	abortedMove = false;   // KT1 hook: AbortNav (03-090) -- the flag belongs to the finished command

	StopSlowGuard();
	CCommandAI::FinishCommand();

	if (owner->unitDef->IsTransportUnit()) {
		CHoverAirMoveType* am = dynamic_cast<CHoverAirMoveType*>(owner->moveType);

		if (am == nullptr || !commandQue.empty())
			return;

		am->SetWantedAltitude(0.0f);
		am->wantToStop = true;
	}
}

bool CMobileCAI::MobileAutoGenerateTarget()
{
	RECOIL_DETAILED_TRACY_ZONE;
	//FIXME merge with CWeapon::AutoTarget()
	assert(commandQue.empty());

	#if (AUTO_GENERATE_ATTACK_ORDERS == 1)
	if (GenerateAttackCmd())
		return (tempOrder = true);
	#endif

	if (owner->UsingScriptMoveType())
		return false;

	lastIdleCheck = gs->frameNum;

	if (owner->HaveTarget()) {
		NonMoving();
		return false;
	}
	if ((owner->pos - lastUserGoal).SqLength2D() <= (MAX_USERGOAL_TOLERANCE_DIST * MAX_USERGOAL_TOLERANCE_DIST)) {
		NonMoving();
		return false;
	}
	if (owner->unitDef->IsHoveringAirUnit()) {
		NonMoving();
		return false;
	}

	return false;
}


// KT1 hook: pr-roster-03 (PARITY: AutoInitiateAttackCommand, unit/tasks/CAcquireTargetTask.cpp:374-620, 850-895): only a gun with the
// flag turns its own pick into an attack of the whole aircraft; the escort guns of a bomber or a transport just fire
static bool KT1MayInitiate(const CUnit* owner, const CWeapon* w)
{
	if (!owner->unitDef->canfly)
		return true;
	const auto it = w->weaponDef->customParams.find("auto_initiate");
	return it != w->weaponDef->customParams.end() && it->second == "1";
}

bool CMobileCAI::GenerateAttackCmd()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canAttack)
		return false;

	if (owner->weapons.empty())
		return false;

	if (!KT1::Core::Lifecycle::TakesEnemies(owner->unitDef->canKamikaze, owner->fireState == FIRESTATE_HOLDFIRE))   // KT1 hook: SP6b
		return false;

	// KT1 hook: port 06-033 hold ground: no idle attack order, so no chase (its weapons still fire in reach)
	if (!KT1::Core::Orders::IdleEngages(KT1::Orders::FireStateOf(KT1::Doors::Now(), owner->id)))
		return false;

	// MOV-PAR M-9: an aircraft landed after going idle (M-1) does not take off to engage
	if (const auto* air = dynamic_cast<const AAirMoveType*>(owner->moveType); air != nullptr && air->aircraftState == AAirMoveType::AIRCRAFT_LANDED)
		return false;

	// MOV-PAR M-9 (parity plan 3): an idle unit looks for targets only just beyond its reach (near the original's 1.05 x range),
	// not maxRange + 200 x moveState^2 elmos: it fires from where it stands and never moves to engage (ExecuteObjectAttack)
	float searchRadius = owner->maxRange * KT1_IDLE_TRACK;

	int newAttackTargetId = -1;

	// pass bogus target-id and weapon-number s.t. script knows context and can set radius
	if (!eventHandler.AllowWeaponTarget(owner->id, -1, -1, 0, &searchRadius))
		return false;

	const SWeaponTarget& curTarget = owner->curTarget;

	const CUnit* tgt = nullptr;
	const CWeapon* wpn = owner->weapons[0];

	if (curTarget.type == Target_Unit) {
		//FIXME when is this the case (unit has target, but CAI doesn't !?)
		const float tgtDistSq = owner->pos.SqDistance2D((tgt = curTarget.unit)->pos);
		const float maxDistSq = Square(searchRadius);

		if (tgtDistSq < maxDistSq)
			if (eventHandler.AllowWeaponTarget(owner->id, tgt->id, wpn->weaponNum, wpn->weaponDef->id, nullptr))
				newAttackTargetId = tgt->id;
	} else {
		if (newAttackTargetId < 0 && owner->fireState >= FIRESTATE_FIREATWILL && (gs->frameNum >= lastIdleCheck + KT1::Core::Rate::Of30(10, GAME_SPEED))) {
			// try getting target from weapons
			bool everyGun = true;
			for (CWeapon* w: owner->weapons) {
				if (!KT1MayInitiate(owner, w)) {
					everyGun = false;
					continue;
				}
				const SWeaponTarget& wTgt = w->GetCurrentTarget();

				// no current target, and nothing to auto-target
				if (!w->HaveTarget() && !w->AutoTarget())
					continue;
				// maybe a current target, but invalid type or category etc
				if (wTgt.type != Target_Unit || !IsValidTarget(wTgt.unit, w))
					continue;
				if (!eventHandler.AllowWeaponTarget(owner->id, wTgt.unit->id, w->weaponNum, w->weaponDef->id, nullptr))
					continue;

				newAttackTargetId = wTgt.unit->id;
				break;
			}

			// get target from wherever
			// supcom: not for a weapon whose target the engine step owns while its gun holds none: the game refuses every result
			// then (SupComTargeting::GunIdle), so the search could not give an order (SIM-CUTS-RANKED R-E)
			// KT1: nor for an aircraft with a gun that may not start an attack: the search does not say which gun it is for
			if (newAttackTargetId < 0 && everyGun && !SupComTargeting::GunIdle(wpn)) {
				tgt = CGameHelper::GetClosestValidTarget(owner->pos, searchRadius, owner->allyteam, this);

				if (tgt != nullptr && eventHandler.AllowWeaponTarget(owner->id, tgt->id, wpn->weaponNum, wpn->weaponDef->id, nullptr))
					newAttackTargetId = tgt->id;
			}
		}
	}

	if (newAttackTargetId < 0)
		return false;

	Command c(CMD_ATTACK, INTERNAL_ORDER, newAttackTargetId);
	c.SetTimeOut(gs->frameNum + GAME_SPEED * 5);
	commandQue.push_front(c);

	commandPos1 = owner->pos;
	commandPos2 = owner->pos;
	return true;
}

bool CMobileCAI::CanWeaponAutoTarget(const CWeapon* weapon) const {
	RECOIL_DETAILED_TRACY_ZONE;
	// check if the weapon actually targets the unit's order-target
	return (!tempOrder || weapon->GetCurrentTarget() != owner->curTarget || weapon->IsFastAutoRetargetingEnabled());
}

void CMobileCAI::StopSlowGuard() {
	RECOIL_DETAILED_TRACY_ZONE;
	if (!slowGuard)
		return;

	slowGuard = false;

	// restore maxWantedSpeed to our current maxSpeed
	// (StartSlowGuard modifies maxWantedSpeed, so we
	// do not know its old value here)
	owner->moveType->SetWantedMaxSpeed(owner->moveType->GetMaxSpeed());
}

void CMobileCAI::StartSlowGuard(float speed) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (slowGuard)
		return;

	slowGuard = true;

	if (speed <= 0.0f)
		return;
	if (commandQue.empty())
		return;
	if (owner->moveType->GetMaxSpeed() < speed)
		return;

	// when guarding, temporarily adopt the maximum
	// (forward) speed of the guardee unit as our own
	// WANTED maximum
	owner->moveType->SetWantedMaxSpeed(speed);
}



void CMobileCAI::CalculateCancelDistance()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// clamp it a bit because the units don't have to turn at max speed
	cancelDistance = std::clamp(Square(owner->moveType->CalcStaticTurnRadius() + (SQUARE_SIZE << 1)), 1024.0f, 2048.0f);
}


/******************************************************************************/
/******************************************************************************/


void CMobileCAI::SetTransportee(CUnit* unit) {
	RECOIL_DETAILED_TRACY_ZONE;
	assert(unit == nullptr || owner->unitDef->IsTransportUnit());

	if (!owner->unitDef->IsTransportUnit())
		return;

	if (orderTarget != nullptr && orderTarget->loadingTransportId == owner->id)
		orderTarget->loadingTransportId = -1;

	SetOrderTarget(unit);

	if (unit == nullptr)
		return;

	CUnit* transport = (unit->loadingTransportId == -1) ? nullptr : unitHandler.GetUnitUnsafe(unit->loadingTransportId);

	// if no loading transport, then assign ourselves
	if (transport == nullptr) {
		unit->loadingTransportId = owner->id;
		return;
	}

	if (transport == owner)
		return;
	// let the closest transport be loadingTransportId, in case of multiple fighting transports
	if (transport->pos.SqDistance(unit->pos) <= owner->pos.SqDistance(unit->pos))
		return;

	unit->loadingTransportId = owner->id;
}


// the height an air transport loads and unloads at: the engine's own, or a supcom_air transport's load height
static float TransporteeWantedHeight(const CUnit* owner, const float3& pos, const CUnit* transportee)
{
	const float h = owner->GetTransporteeWantedHeight(pos, transportee);

	if (const auto* scmt = dynamic_cast<const CSupComAirMoveType*>(owner->moveType))
		return scmt->TransportHeight(pos, h);

	return h;
}

// whether an air transport is close enough to wantedPos to take or set down its cargo: the engine's 3D radius,
// or for a supcom_air transport with a load height the 2D radius at that height (within half an elmo)
static bool InDockingRange(const CUnit* owner, const float3& wantedPos, float radius)
{
	if (const auto* scmt = dynamic_cast<const CSupComAirMoveType*>(owner->moveType); scmt != nullptr && scmt->HoldsLoadHeight())
		return (owner->pos.SqDistance2D(wantedPos) < Square(radius) && std::abs(owner->pos.y - wantedPos.y) <= 0.5f);

	return (owner->pos.SqDistance(wantedPos) < Square(radius));
}

static bool SupComUnloadAll(const CUnit* owner)
{
	const auto& cp = owner->unitDef->customParams;
	const auto it = cp.find("supcom_unload_all");
	return (it != cp.end() && it->second != "0" && !it->second.empty());
}

// KT1 hook: every rider goes in one step, each where it hangs (parity); a def with a set-down interval of its own (the
// design set) lets them go one at a time to the ordered point
static bool SetsDownTogether(const CUnit* owner)
{
	const auto& cp = owner->unitDef->customParams;
	const auto Num = [&cp](const char* key) {
		const auto it = cp.find(key);
		return (it != cp.end())? static_cast<float>(std::atof(it->second.c_str())): 0.0f;
	};
	const float most = std::max({Num("spc_slots_small"), Num("spc_slots_medium"), Num("spc_slots_large")});
	return KT1::Core::Cargo::LetsGoTogether(SupComUnloadAll(owner), Num("spc_unload_interval"), static_cast<int32_t>(most));
}

// KT1 hook: MO10a, an air transport that sets everyone down in one step: where it goes is chosen for the transport
static bool DropsForTransport(const CUnit* owner) { return (owner->unitDef->canfly && SetsDownTogether(owner)); }

void CMobileCAI::ExecuteLoadUnits(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (c.GetNumParams()) {
		case 1: {
			// load single unit
			CUnit* unit = unitHandler.GetUnit(c.GetParam(0));

			if (unit == nullptr) {
				StopMoveAndFinishCommand();
				return;
			}

			if (c.IsInternalOrder()) {
				// internally issued by MobileCAI
				if (unit->commandAI->commandQue.empty()) {
					if (!LoadStillValid(unit)) {
						StopMoveAndFinishCommand();
						return;
					}
				} else {
					const Command& currentUnitCommand = unit->commandAI->commandQue[0];

					if ((currentUnitCommand.GetID() == CMD_LOAD_ONTO) && (currentUnitCommand.GetNumParams() == 1) && (int(currentUnitCommand.GetParam(0)) == owner->id)) {
						if ((unit->moveType->progressState == AMoveType::Failed) && (owner->moveType->progressState == AMoveType::Failed)) {
							unit->commandAI->FinishCommand();
							StopMoveAndFinishCommand();
							return;
						}
					} else if (!LoadStillValid(unit)) {
						StopMoveAndFinishCommand();
						return;
					}
				}
			}

			if (inCommand == CMD_LOAD_UNITS) {
				if (!owner->script->IsBusy())
					StopMoveAndFinishCommand();

				return;
			}

			if (!owner->CanTransport(unit) || !UpdateTargetLostTimer(int(c.GetParam(0)))) {
				StopMoveAndFinishCommand();
				return;
			}

			{
				SetTransportee(unit);

				CHoverAirMoveType* am = dynamic_cast<CHoverAirMoveType*>(owner->moveType);

				const float sqUnitDist = unit->pos.SqDistance2D(owner->pos);
				const float loadRadius = owner->unitDef->loadingRadius;

				// KT1 hook MO10: a rider that was handed over waits below and is lifted from there; the transport stays put
				const bool handed = (am != nullptr && KT1::PickupApi::HandedOver(owner->id, unit->id));
				const bool inLoadingRadius = (handed || sqUnitDist <= Square(loadRadius));
				// subtract 1 square to account for PFS/GMT inaccuracy
				const bool outOfRange = (owner->moveType->goalPos.SqDistance2D(unit->pos) > Square(loadRadius - SQUARE_SIZE));
				const bool moveCloser = (!inLoadingRadius && (!owner->IsMoving() || (am != nullptr && am->aircraftState != AAirMoveType::AIRCRAFT_FLYING)));

				if (!handed && (outOfRange || moveCloser))
					SetGoal(unit->pos, owner->pos, std::min(64.0f, loadRadius));

				if (inLoadingRadius) {
					float3 wantedPos = unit->pos;

					if (am != nullptr) {
						// handle air transports differently
						if (handed) {   // KT1 hook MO10
							wantedPos.x = owner->pos.x;
							wantedPos.z = owner->pos.z;
						}
						wantedPos.y = TransporteeWantedHeight(owner, wantedPos, unit);

						// calls am->StartMoving() which sets forceHeading to false (and also
						// changes aircraftState, possibly in mid-pickup) --> must check that
						// wantedPos == goalPos using some epsilon tolerance
						// we do not want the forceHeading change at point of pickup because
						// am->UpdateHeading() will suddenly notice a large deltaHeading and
						// break the DOCKING_ANGLE constraint so call am->ForceHeading() next
						SetGoal(wantedPos, owner->pos, 1.0f);

						am->ForceHeading(owner->GetTransporteeWantedHeading(unit));
						am->SetWantedAltitude(wantedPos.y - CGround::GetHeightAboveWater(wantedPos.x, wantedPos.z));
						am->maxDrift = 1.0f;

						// FIXME: kill the hardcoded constants, use the command's radius
						const bool isInRange = InDockingRange(owner, wantedPos, AIRTRANSPORT_DOCKING_RADIUS);
						const bool isAligned = SupComUnloadAll(owner) || (std::abs(owner->heading - unit->heading) < AIRTRANSPORT_DOCKING_ANGLE);   // supcom: a keyed transport docks at any heading
						const bool isUpright = (owner->updir.dot(UpVector) > 0.995f);

						if (!eventHandler.AllowUnitTransportLoad(owner, unit, wantedPos, isInRange && isAligned && isUpright))
							return;

						am->SetAllowLanding(false);
						am->SetWantedAltitude(0.0f);

						const std::vector<int32_t> together = KT1::PickupApi::BoardWith(owner->id, unit->id);
						owner->script->BeginTransport(unit);
						SetTransportee(nullptr);
						owner->AttachUnit(unit, owner->script->QueryTransport(unit));

						// KT1 hook MO10 (PARITY:faf-re CUnitCallTransport.cpp:234-298): no queue; every rider below rises in this step.
						// Their own queued loads then end by themselves
						for (const int32_t id: together) {
							CUnit* rider = unitHandler.GetUnit(id);
							if (rider == nullptr || rider->isDead || !owner->CanTransport(rider))
								continue;
							owner->script->BeginTransport(rider);
							owner->AttachUnit(rider, owner->script->QueryTransport(rider));
						}

						StopMoveAndFinishCommand();
					} else {
						if (!eventHandler.AllowUnitTransportLoad(owner, unit, wantedPos, true))
							return;

						inCommand = CMD_LOAD_UNITS;

						StopMove();
						owner->script->TransportPickup(unit);
					}

					return;
				}

				if (owner->moveType->progressState != AMoveType::Failed || sqUnitDist >= Square(200.0f))
					return;

				// if we're pretty close already but CGroundMoveType fails because it considers
				// the goal clogged (with the future passenger...), just try to move to the
				// point halfway between the transport and the passenger.
				SetGoal((unit->pos + owner->pos) * 0.5f, owner->pos);
			}
		} break;

		case 4: {
			// area-load, avoid infinite loops
			if (lastCommandFrame == gs->frameNum)
				return;

			lastCommandFrame = gs->frameNum;

			const float3 pos = c.GetPos(0);
			const float radius = c.GetParam(3);

			CUnit* unit = FindUnitToTransport(pos, radius);

			if (unit != nullptr && owner->CanTransport(unit)) {
				commandQue.push_front(Command(CMD_LOAD_UNITS, c.GetOpts() | INTERNAL_ORDER, unit->id));
				inCommand = CMD_STOP;

				SlowUpdate();
				return;
			}

			StopMoveAndFinishCommand();
			return;
		} break;
	}
}


void CMobileCAI::ExecuteUnloadUnits(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (lastCommandFrame == gs->frameNum)
		return;

	lastCommandFrame = gs->frameNum;

	if (owner->transportedUnits.empty()) {
		StopMoveAndFinishCommand();
		return;
	}

	switch (owner->unitDef->transportUnloadMethod) {
		case UNLOAD_LAND: {
			UnloadUnits_Land(c);
		} break;
		case UNLOAD_DROP: {
			if (owner->unitDef->canfly) {
				UnloadUnits_Drop(c);
			} else {
				UnloadUnits_Land(c);
			}
		} break;
		case UNLOAD_LANDFLOOD: {
			UnloadUnits_LandFlood(c);
		} break;
		default: {
			UnloadUnits_Land(c);
		} break;
	}
}


void CMobileCAI::ExecuteUnloadUnit(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (inCommand == CMD_UNLOAD_UNIT) {
		if (!owner->script->IsBusy())
			StopMoveAndFinishCommand();

		return;
	}

	if (owner->transportedUnits.empty()) {
		StopMoveAndFinishCommand();
		return;
	}

	// new methods
	switch (owner->unitDef->transportUnloadMethod) {
		case UNLOAD_LAND: UnloadLand(c); break;
		case UNLOAD_DROP: {
			if (owner->unitDef->canfly) {
				UnloadDrop(c);
			} else {
				UnloadLand(c);
			}
		} break;
		case UNLOAD_LANDFLOOD: UnloadLandFlood(c); break;

		default: UnloadLand(c); break;
	}
}


bool CMobileCAI::AllowedCommand(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!CCommandAI::AllowedCommand(c, fromSynced))
		return false;

	if (!owner->unitDef->IsTransportUnit())
		return true;

	switch (c.GetID()) {
		case CMD_UNLOAD_UNIT:
		case CMD_UNLOAD_UNITS: {
			const auto& transportees = owner->transportedUnits;

			// allow unloading empty transports for easier setup of transport bridges
			if (transportees.empty())
				return true;

			if (c.GetNumParams() == 5) {
				if (fromSynced) {
					// point transported buildings (...) in their wanted direction after unloading
					for (const CUnit::TransportedUnit& tu: transportees) {
						tu.unit->buildFacing = std::abs(int(c.GetParam(4))) % NUM_FACINGS;
					}
				}
			}

			if (c.GetNumParams() >= 4 && DropsForTransport(owner)) {
				// KT1 hook: MO10a, whoever cannot stand there stays aboard; the order itself needs only a place for the transport
				float3 spot;
				const bool carried = c.GetID() == CMD_UNLOAD_UNITS || std::any_of(transportees.begin(), transportees.end(),
					[&c](const CUnit::TransportedUnit& tu) { return c.GetParam(3) == static_cast<float>(tu.unit->id); });
				return (carried && FindTransportDropSpot(c.GetPos(0), spot));
			}

			if (c.GetNumParams() >= 4) {
				// find unload positions for transportees (WHY can this run in unsynced context?)
				for (const CUnit::TransportedUnit& tu: transportees) {
					const CUnit* u = tu.unit;
					if (c.GetID() == CMD_UNLOAD_UNIT && c.GetParam(3) != static_cast<float>(u->id))
						continue;

					const float radius = (c.GetID() == CMD_UNLOAD_UNITS)? c.GetParam(3): 0.0f;
					const float spread = u->radius * owner->unitDef->unloadSpread;

					float3 foundPos;

					if (FindEmptySpot(u, c.GetPos(0), radius, spread, foundPos, fromSynced))
						return true;
					if (FindNearestDropSpot(tu.unit, c.GetPos(0), foundPos))
						return true;

					 // FIXME: support arbitrary unloading order for other unload types also
					if (owner->unitDef->transportUnloadMethod != UNLOAD_LAND)
						return false;
				}

				// no empty spot found for any transported unit
				return false;
			}

			break;
		}
	}

	return true;
}


bool CMobileCAI::FindEmptySpot(const CUnit* unloadee, const float3& center, float radius, float spread, float3& found, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const UnitDef* unitDef = owner->unitDef;

	const float sqSpreadDiv = (spread * spread) / 100.0f;
	const float maxAttempts = std::clamp(sqSpreadDiv, 100.0f, 1000.0f);

	// radius is the size of the command unloading-zone (e.g. dragged by player);
	// spread is the *minimum* distance between any pair of unloaded units which
	// also has to respect radius
	radius = std::max(radius, static_cast<float>(SQUARE_SIZE));
	spread = std::clamp(spread, static_cast<float>(SQUARE_SIZE), radius);

	// more attempts for larger unloading zones
	for (int a = 0; a < maxAttempts; ++a) {
		float3 delta;
		float3 pos = -OnesVector;

		const int bmax = std::max(10, a / 10);

		for (int b = 0; (b < bmax && !pos.IsInBounds()); ++b) {
			// uniform polar-coordinate sampling
			// FIXME:
			//   using a deterministic technique might be better, since it would allow an
			//   unload command to be tested for validity from unsynced (with predictable
			//   results)
			const float len = (fromSynced? gsRNG.NextFloat(): guRNG.NextFloat());
			const float ang = (fromSynced? gsRNG.NextFloat(): guRNG.NextFloat());
			const float  sr = math::sqrt(len);

			delta.x = sr * math::cos(ang * math::TWOPI) * radius;
			delta.z = sr * math::sin(ang * math::TWOPI) * radius;
			pos = center + delta;
		}

		if (!pos.IsInBounds())
			continue;

		// check slope and depth constraints; returns loading height in pos.y on success
		if (!owner->CanLoadUnloadAtPos(pos, unloadee, &pos.y))
			continue;

		// adjust to mid-position
		pos.y -= unloadee->radius;

		// passing spread as query-radius ensures units are spaced at least
		// this far apart, since <units> will be non-empty if pos is closer
		// to a previous unloadee than <spread> elmos
		QuadFieldQuery qfQuery;
		quadField.GetSolidsExact(qfQuery, pos, spread, 0xFFFFFFFF, CSolidObject::CSTATE_BIT_SOLIDOBJECTS);

		if (unitDef->IsAirUnit() && (qfQuery.solids->size() > 1 || (qfQuery.solids->size() == 1 && (*qfQuery.solids)[0] != owner)))
			continue;
		// ground-transports want the sampled position to be entirely free
		if (!unitDef->IsAirUnit() && !qfQuery.solids->empty())
			continue;

		found = pos;
		return true;
	}

	return false;
}


CUnit* CMobileCAI::FindUnitToTransport(float3 center, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	CUnit* bestUnit = nullptr;
	float bestDist = std::numeric_limits<float>::max();

	QuadFieldQuery qfQuery;
	quadField.GetUnitsExact(qfQuery, center, radius);

	for (CUnit* unit: *qfQuery.units) {
		const float dist = unit->pos.SqDistance2D(owner->pos);

		if (unit->loadingTransportId != -1 && unit->loadingTransportId != owner->id) {
			const CUnit* trans = unitHandler.GetUnitUnsafe(unit->loadingTransportId);

			// don't refuse to load a unit if an enemy transport is trying to at the same time
			if ((trans != nullptr) && teamHandler.AlliedTeams(owner->team, trans->team))
				continue;
		}

		if (dist >= bestDist)
			continue;
		if (!owner->CanTransport(unit))
			continue;

		if (unit->losStatus[owner->allyteam] & (LOS_INRADAR | LOS_INLOS)) {
			bestDist = dist;
			bestUnit = unit;
		}
	}

	return bestUnit;
}


bool CMobileCAI::LoadStillValid(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (commandQue.size() < 2)
		return false;

	const Command& cmd = commandQue[1];

	// we are called from ExecuteLoadUnits only in the case that
	// that commandQue[0].id == CMD_LOAD_UNITS, so if the second
	// command is NOT an area- but a single-unit-loading command
	// (which has one parameter) then the first one will be valid
	// (ELU keeps pushing CMD_LOAD_UNITS as long as there are any
	// units to pick up)
	//
	if (cmd.GetID() != CMD_LOAD_UNITS || cmd.GetNumParams() != 4)
		return true;

	const float3& cmdPos = cmd.GetPos(0);

	// check slope and depth constraints
	if (!owner->CanLoadUnloadAtPos(cmdPos, unit))
		return false;

	return (unit->pos.SqDistance2D(cmdPos) <= Square(cmd.GetParam(3) * 2.0f));
}


// KT1 hook: an air transport told to unload where no rider can stand (a cliff, a structure) sets down at the nearest
// place that fits (Core/Cargo/DropSearch.h). A point over water stays as ordered: the riders that cannot stand there stay
// aboard.
bool CMobileCAI::FindNearestDropSpot(CUnit* unloadee, const float3& center, float3& found)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canfly || !SupComUnloadAll(owner) || CGround::GetHeightReal(center.x, center.z) < 0.0f)
		return false;

	const auto At = [&](const KT1::Core::Cargo::DropPoint& p) {
		float3 pos(p.x, 0.0f, p.z);
		pos.y = pos.IsInBounds() ? owner->GetTransporteeWantedHeight(pos, unloadee) - unloadee->radius : 0.0f;
		return pos;
	};
	const float step = std::max(owner->xsize, owner->zsize) * SQUARE_SIZE * KT1::Core::Cargo::DROP_STEP_SIDES;
	const auto spot = KT1::Core::Cargo::NearestDrop({center.x, center.z}, {owner->pos.x, owner->pos.z}, step, [&](const KT1::Core::Cargo::DropPoint& p) {
		const float3 pos = At(p);
		return pos.IsInBounds() && SpotIsClearIgnoreSelf(pos, unloadee);
	});

	if (!spot)
		return false;

	found = At(*spot);
	return true;
}


// KT1 hook: MO10a, the longer footprint side of an air transport in map squares: the original's own (customParams frm_footprint),
// for the engine rounds a side of 3 or 7 up
static int DropSide(const CUnit* owner)
{
	const auto it = owner->unitDef->customParams.find("frm_footprint");
	const int own = (it != owner->unitDef->customParams.end())? std::atoi(it->second.c_str()): 0;
	return ((own > 0)? own: std::max(owner->xsize, owner->zsize));
}

// KT1 hook: MO10a, Core/Cargo/DropSearch.h TransportFits on this map
bool CMobileCAI::TransportFitsAt(const float3& pos, bool waterOrder) const
{
	const int side = DropSide(owner);
	const float half = 0.5f * side * SQUARE_SIZE;
	if (pos.x < half || pos.z < half || pos.x > mapDims.mapx * SQUARE_SIZE - half || pos.z > mapDims.mapy * SQUARE_SIZE - half)
		return false;

	const auto tier = owner->unitDef->customParams.find("eco_tier");
	const bool giant = (tier != owner->unitDef->customParams.end() && std::atoi(tier->second.c_str()) >= 4);   // PARITY: blueprints-units.lua:603, no CANLANDONWATER

	return KT1::Core::Cargo::TransportFits({pos.x, pos.z}, side, SQUARE_SIZE, waterOrder && !giant,
		[](float x, float z) { return CGround::GetHeightReal(x, z); },
		[this](float x1, float z1, float x2, float z2) {
			constexpr float REACH = 8.0f * SQUARE_SIZE;   // DESIGN: no rider's own half side is longer
			QuadFieldQuery falling;
			quadField.GetUnitsExact(falling, float3(x1 - REACH, 0.0f, z1 - REACH), float3(x2 + REACH, 0.0f, z2 + REACH));
			for (const CUnit* u: *falling.units) {
				if (u->IsFalling() && KT1::Core::Cargo::FallsInto({u->pos.x, u->pos.z}, u->xsize * SQUARE_SIZE, u->zsize * SQUARE_SIZE, x1, z1, x2, z2))
					return true;
			}
			for (int z = static_cast<int>(z1 / SQUARE_SIZE); z < static_cast<int>(std::ceil(z2 / SQUARE_SIZE)); ++z) {
				for (int x = static_cast<int>(x1 / SQUARE_SIZE); x < static_cast<int>(std::ceil(x2 / SQUARE_SIZE)); ++x) {
					const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
					for (size_t i = 0; i < cell.size(); ++i) {
						const CUnit* u = dynamic_cast<const CUnit*>(cell[i]);
						if (u != nullptr && u != owner && (u->unitDef->IsImmobileUnit() || !u->IsMoving()))
							return true;
					}
				}
			}
			return false;
		});
}

bool CMobileCAI::FindTransportDropSpot(const float3& center, float3& found)
{
	const float step = DropSide(owner) * SQUARE_SIZE * KT1::Core::Cargo::DROP_STEP_SIDES;
	const bool waterOrder = CGround::GetHeightReal(center.x, center.z) < 0.0f;   // PARITY: Unit.cpp:15569-15580, asked once, at the ordered point
	const auto spot = KT1::Core::Cargo::NearestDrop({center.x, center.z}, {owner->pos.x, owner->pos.z}, step,
		[this, waterOrder](const KT1::Core::Cargo::DropPoint& p) { return TransportFitsAt(float3(p.x, 0.0f, p.z), waterOrder); });
	if (!spot)
		return false;

	found = float3(spot->x, CGround::GetHeightAboveWater(spot->x, spot->z), spot->z);
	return true;
}


// KT1 hook: whether a rider can stand where it hangs: ground its class may stand on, and no structure under its footprint
static bool RiderStands(const CUnit* owner, const CUnit* rider)
{
	if (!rider->pos.IsInBounds() || !owner->CanLoadUnloadAtPos(rider->pos, rider))
		return false;

	const int x0 = static_cast<int>(rider->pos.x / SQUARE_SIZE) - rider->xsize / 2;
	const int z0 = static_cast<int>(rider->pos.z / SQUARE_SIZE) - rider->zsize / 2;

	for (int z = std::max(z0, 0); z < std::min(z0 + rider->zsize, mapDims.mapy); ++z) {
		for (int x = std::max(x0, 0); x < std::min(x0 + rider->xsize, mapDims.mapx); ++x) {
			const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
			for (size_t i = 0; i < cell.size(); ++i) {
				const CUnit* u = dynamic_cast<const CUnit*>(cell[i]);
				if (u != nullptr && u != rider && u->unitDef->IsImmobileUnit())
					return false;
			}
		}
	}

	return true;
}


bool CMobileCAI::SpotIsClear(float3 pos, CUnit* unloadee)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// check slope and depth constraints
	if (!owner->CanLoadUnloadAtPos(pos, unloadee))
		return false;

	const float numSquares = math::ceil(unloadee->radius / SQUARE_SIZE);
	const float queryRadius = std::max(1.0f, numSquares) * SQUARE_SIZE;

	return (quadField.NoSolidsExact(pos, queryRadius, 0xFFFFFFFF, CSolidObject::CSTATE_BIT_SOLIDOBJECTS));
}


bool CMobileCAI::SpotIsClearIgnoreSelf(float3 pos, CUnit* unloadee)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// check slope and depth constraints
	if (!owner->CanLoadUnloadAtPos(pos, unloadee))
		return false;

	const float numSquares = math::ceil(unloadee->radius / SQUARE_SIZE);
	const float queryRadius = std::max(1.0f, numSquares) * SQUARE_SIZE;

	QuadFieldQuery qfQuery;
	quadField.GetSolidsExact(qfQuery, pos, queryRadius, 0xFFFFFFFF, CSolidObject::CSTATE_BIT_SOLIDOBJECTS);

	for (auto objectsIt = qfQuery.solids->begin(); objectsIt != qfQuery.solids->end(); ++objectsIt) {
		// check if the queried objects are actually in the transport
		const auto pred = [&objectsIt](const CUnit::TransportedUnit& tu) { return (*objectsIt == tu.unit); };
		const auto iter = std::find_if(owner->transportedUnits.cbegin(), owner->transportedUnits.cend(), pred);

		if ((iter == owner->transportedUnits.cend()) && (*objectsIt != owner))
			return false;
	}

	return true;
}


bool CMobileCAI::FindEmptyDropSpots(float3 startpos, float3 endpos, std::vector<float3>& dropSpots)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (dynamic_cast<CHoverAirMoveType*>(owner->moveType) == nullptr)
		return false;

	const float maxDist = startpos.SqDistance(endpos);
	const float3 spreadVector = (endpos - startpos).Normalize() * owner->unitDef->unloadSpread;

	const auto& transportees = owner->transportedUnits;
	auto ti = transportees.begin();

	float3 nextPos = startpos - spreadVector * ti->unit->radius;

	// remaining spots
	while (ti != transportees.end()) {
		const float3 gap = spreadVector * ti->unit->radius;
		const float3 previous = nextPos;
		nextPos += gap;

		if (startpos.SqDistance(nextPos) > maxDist)
			break;

		nextPos.y = CGround::GetHeightAboveWater(nextPos.x, nextPos.z);

		// check landing spot is ok for landing on
		if (!SpotIsClear(nextPos, ti->unit)) {
			// A drop directly below a stationary transport can have no
			// horizontal approach. Do not retry the same blocked spot forever.
			if (nextPos.x == previous.x && nextPos.z == previous.z) break;
			continue;
		}

		dropSpots.push_back(nextPos);
		nextPos += gap;
		++ti;
	}

	return (!dropSpots.empty());
}


void CMobileCAI::UnloadUnits_Land(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto& transportees = owner->transportedUnits;
	const CUnit* transportee = nullptr;

	float3 unloadPos;

	// KT1 hook: MO10a, one place for the whole load, chosen for the transport; over deep water nobody may go, and the order ends there
	if (DropsForTransport(owner)) {
		unloadPos = owner->pos;
		if (abortedMove || FindTransportDropSpot(c.GetPos(0), unloadPos)) {
			Command drop(CMD_UNLOAD_UNIT, c.GetOpts() | INTERNAL_ORDER, unloadPos);
			drop.PushParam(transportees.front().unit->id);
			commandQue.push_front(drop);
			SlowUpdate();
			return;
		}
		StopMoveAndFinishCommand();
		return;
	}

	for (const CUnit::TransportedUnit& tu: transportees) {
		const float3 pos = abortedMove ? owner->pos : c.GetPos(0);

		const float radius = c.GetParam(3);
		const float spread = (tu.unit)->radius * owner->unitDef->unloadSpread;

		if (FindEmptySpot(tu.unit, pos, radius, spread, unloadPos)) {
			transportee = tu.unit;
			break;
		}
	}

	if (transportee == nullptr && !abortedMove) {
		for (const CUnit::TransportedUnit& tu: transportees) {
			if (FindNearestDropSpot(tu.unit, c.GetPos(0), unloadPos)) {
				transportee = tu.unit;
				break;
			}
		}
	}

	if (transportee != nullptr) {
		Command c2(CMD_UNLOAD_UNIT, c.GetOpts() | INTERNAL_ORDER, unloadPos);
		c2.PushParam(transportee->id);
		commandQue.push_front(c2);
		SlowUpdate();
		return;
	}

	StopMoveAndFinishCommand();
}


void CMobileCAI::UnloadUnits_Drop(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto& transportees = owner->transportedUnits;

	const auto opts = c.GetOpts();  // FinishCommand pops c before the per-unit drops are queued.
	const float3 startingDropPos = c.GetPos(0);
	const float3 approachVector = (startingDropPos - owner->pos).Normalize();

	std::vector<float3> dropSpots;

	const bool canUnload = FindEmptyDropSpots(startingDropPos, startingDropPos + approachVector * std::max(16.0f, c.GetParam(3)), dropSpots);

	StopMoveAndFinishCommand();

	if (canUnload) {
		auto ti = transportees.begin();
		auto di = dropSpots.rbegin();

		for (; ti != transportees.end() && di != dropSpots.rend(); ++ti, ++di) {
			commandQue.push_front(Command(CMD_UNLOAD_UNIT, opts | INTERNAL_ORDER, *di));
		}

		SlowUpdate();
	}
}


void CMobileCAI::UnloadUnits_LandFlood(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1 hook: AbortNav (03-090) -- drop where it stands instead of travelling on.
	const bool dropHere = abortedMove;
	if (dropHere)
		abortedMove = false;

	float3 pos = dropHere ? owner->pos : c.GetPos(0);
	float3 found;

	const float radius = c.GetParam(3);
	const float dist = std::max(64.0f, owner->unitDef->loadingRadius - radius);

	if (!dropHere && pos.SqDistance2D(owner->pos) > dist) {
		SetGoal(pos, owner->pos, dist);
		return;
	}

	const auto& transportees = owner->transportedUnits;
	const CUnit* transportee = transportees[0].unit;

	if (FindEmptySpot(transportee, pos, radius, transportee->radius * owner->unitDef->unloadSpread, found)) {
		commandQue.push_front(Command(CMD_UNLOAD_UNIT, c.GetOpts() | INTERNAL_ORDER, found));
		SlowUpdate();
		return;
	}

	StopMoveAndFinishCommand();
}

static constexpr CUnit* GetTransporteeFromUnloadOrder(const Command& c, const auto &transportees)
{
	if (transportees.empty())
		return nullptr;

	if (c.GetNumParams() < 4)
		return transportees[0].unit;

	const float transporteeID = c.GetParam(3);
	for (const auto &transportee : transportees)
		if (static_cast<float>(transportee.unit->id) == transporteeID)
			return transportee.unit;

	return nullptr;
}

void CMobileCAI::UnloadLand(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// default unload
	CHoverAirMoveType* am = nullptr;

	// KT1 hook: AbortNav (03-090) -- drop where it stands instead of travelling on.
	const bool dropHere = abortedMove;
	if (dropHere)
		abortedMove = false;

	float3 wantedPos = dropHere ? owner->pos : c.GetPos(0);

	const auto& transportees = owner->transportedUnits;

	if (!dropHere)
		SetGoal(wantedPos, owner->pos);

	const auto transportee = GetTransporteeFromUnloadOrder(c, transportees);
	if (transportee == nullptr) {
		StopMoveAndFinishCommand(); // FIXME: UnloadLandFlood() has just FinishCommand here, is the difference meaningful?
		return;
	}

	if (!dropHere && wantedPos.SqDistance2D(owner->pos) >= Square(owner->unitDef->loadingRadius * 0.9f))
		return;

	wantedPos.y = TransporteeWantedHeight(owner, wantedPos, transportee);

	if ((am = dynamic_cast<CHoverAirMoveType*>(owner->moveType)) == nullptr) {
		if (!eventHandler.AllowUnitTransportUnload(owner, transportee, wantedPos, true))
			return;

		inCommand = CMD_UNLOAD_UNIT;

		StopMove();
		owner->script->TransportDrop(transportee, wantedPos);
		return;
	}

	{
		// handle air transports differently
		SetGoal(wantedPos, owner->pos);

		am->SetWantedAltitude(wantedPos.y - CGround::GetHeightAboveWater(wantedPos.x, wantedPos.z));
		am->ForceHeading(owner->GetTransporteeWantedHeading(transportee));

		am->maxDrift = 1.0f;

		// FIXME: kill the hardcoded constants, use the command's radius
		// NOTE: 2D distance-check would mean units get dropped from air
		const bool isInRange = InDockingRange(owner, wantedPos, AIRTRANSPORT_DOCKING_RADIUS);
		const bool isAligned = SupComUnloadAll(owner) || (std::abs(owner->heading - am->GetForcedHeading()) < AIRTRANSPORT_DOCKING_ANGLE);   // supcom: a keyed transport sets down at any heading
		const bool isUpright = (owner->updir.dot(UpVector) > 0.99f);

		if (!eventHandler.AllowUnitTransportUnload(owner, transportee, wantedPos, isInRange && isAligned && isUpright))
			return;

		wantedPos.y -= transportee->radius;

		const bool forTransport = DropsForTransport(owner);   // KT1 hook: MO10a
		if (forTransport && !dropHere && !TransportFitsAt(wantedPos, CGround::GetHeightReal(wantedPos.x, wantedPos.z) < 0.0f)) {
			// taken since the order was given: on to the nearest place that suits, if there is one
			float3 spot;
			if (FindTransportDropSpot(wantedPos, spot)) {
				c.SetPos(0, spot);
				SetGoal(spot + UpVector * transportee->model->height, owner->pos);
				return;
			}
		} else if (!forTransport && !SpotIsClearIgnoreSelf(wantedPos, transportee)) {
			// chosen spot is no longer clear to land, choose a new one
			// if a new spot cannot be found, don't unload at all
			float3 newWantedPos;

			if (FindEmptySpot(transportee, wantedPos, std::max(16.0f * SQUARE_SIZE, transportee->radius * 4.0f), transportee->radius, newWantedPos)) {
				c.SetPos(0, newWantedPos);
				SetGoal(newWantedPos + UpVector * transportee->model->height, owner->pos);
				return;
			}
			if (!dropHere && FindNearestDropSpot(transportee, wantedPos, newWantedPos) && newWantedPos.SqDistance2D(wantedPos) > 1.0f) {
				c.SetPos(0, newWantedPos);
				SetGoal(newWantedPos + UpVector * transportee->model->height, owner->pos);
				return;
			}
		} else {
			// a supcom transport holding its load height releases the cargo in the air (it falls to the ground), not
			// hanging at that height as DetachUnit would leave it (recheck 03-025)
			const auto* scmt = dynamic_cast<const CSupComAirMoveType*>(owner->moveType);
			const bool dropFromAir = (scmt != nullptr && scmt->HoldsLoadHeight());
			const bool together = SetsDownTogether(owner);
			const auto release = [&](CUnit* u) {
				// any rider still clear of the ground when let go falls to it; DetachUnit would leave it hanging in the
				// air (owner playtest 2026-12-17: a Commander set down from a transport stayed floating)
				const float aboveGround = u->pos.y - CGround::GetHeightReal(u->pos.x, u->pos.z);
				if (dropFromAir || aboveGround > 1.0f) {
					const auto walk = KT1::Core::Cargo::AfterLanding(together, {u->pos.x, u->pos.z}, {wantedPos.x, wantedPos.z});
					owner->DetachUnitFromAir(u, {walk.x, wantedPos.y, walk.z});
				} else {
					owner->DetachUnit(u);
				}
			};

			// The first child of UNLOAD_UNITS names a rider too. Only an explicit
			// single-rider order should leave the other passengers aboard.
			const bool areaChild = c.IsInternalOrder() && commandQue.size() > 1 && commandQue[1].GetID() == CMD_UNLOAD_UNITS;
			const bool batch = KT1::Core::Cargo::ReleaseBatch(SupComUnloadAll(owner), c.GetNumParams() >= 4, areaChild);
			// the original's detach waits for ground contact (Attachment.h MayRelease): keep descending, retry next update
			const float groundHere = CGround::GetHeightAboveWater(owner->pos.x, owner->pos.z);   // the surface: over deep water the sea floor would never be near
			const float hover = scmt != nullptr ? scmt->TransportHeight(owner->pos, groundHere) - groundHere : 0.0f;
			if (!KT1::Core::Carry::MayRelease(transportee->unitDef->canfly, transportee->pos.y - CGround::GetHeightAboveWater(transportee->pos.x, transportee->pos.z), hover))
				return;

			std::vector<CUnit*> rest;
			if (batch) {
				rest.reserve(transportees.size());
				for (const CUnit::TransportedUnit& tu: transportees)
					if (tu.unit != transportee) rest.push_back(tu.unit);
			}

			// the original's detach checks every rider where it hangs; those that cannot stand there stay aboard
			const std::vector<CUnit*> riders = KT1::Core::Cargo::UnloadRiders<CUnit*>(transportee, rest, together, [this](const CUnit* u) { return RiderStands(owner, u); });
			for (CUnit* u: riders) {
				if (u != transportee && !eventHandler.AllowUnitTransportUnload(owner, u, wantedPos, true))
					continue;
				release(u);
			}

			// nobody can stand here: the area order ends with them aboard, else it would send its next child to the same place for ever
			// (PARITY: faf-re CUnitUnloadUnits.cpp:316-324: a load let go together ends the order, whoever is still aboard)
			if ((riders.empty() || forTransport) && areaChild)
				commandQue.erase(commandQue.begin() + 1);

			if (transportees.empty()) {
				am->SetAllowLanding(true);
				owner->script->EndTransport();
			}
		}

		// move the transport away slightly
		SetGoal(owner->pos + owner->frontdir * 20.0f, owner->pos);
		FinishCommand();
	}
}


void CMobileCAI::UnloadDrop(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 pos = c.GetPos(0);

	// head towards goal
	// note that HoverAirMoveType must be modified to allow
	// non-stop movement through goals for this to work well
	if (owner->moveType->goalPos.SqDistance2D(pos) > Square(20.0f))
		SetGoal(pos, owner->pos);

	CHoverAirMoveType* am = dynamic_cast<CHoverAirMoveType*>(owner->moveType);
	CUnit* transportee = GetTransporteeFromUnloadOrder(c, owner->transportedUnits);
	if (transportee == nullptr) {
		StopMoveAndFinishCommand();
		return;
	}

	if (am != nullptr) {
		pos.y = CGround::GetHeightAboveWater(pos.x, pos.z);
		am->maxDrift = 1.0f;

		// if near target or passed it accidentally, drop unit
		if (owner->pos.SqDistance2D(pos) < Square(40.0f) || (((pos - owner->pos).Normalize()).SqDistance(owner->frontdir) > 0.25 && owner->pos.SqDistance2D(pos)< (205*205))) {
			am->SetAllowLanding(false);

			owner->script->EndTransport();
			owner->DetachUnitFromAir(transportee, pos);
			if (owner->transportedUnits.empty())
				am->SetAllowLanding(true);

			FinishCommand();
		}
	} else {
		inCommand = CMD_UNLOAD_UNIT;

		StopMove();
		owner->script->TransportDrop(transportee, pos);
	}
}


void CMobileCAI::UnloadLandFlood(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// land, then release all units at once

	float3 wantedPos = c.GetPos(0);

	const auto& transportees = owner->transportedUnits;

	SetGoal(wantedPos, owner->pos);

	const auto transportee = GetTransporteeFromUnloadOrder(c, transportees);
	if (transportee == nullptr) {
		FinishCommand(); // FIXME: UnloadLand() has StopMoveAndFinishCommand here, is the difference meaningful?
		return;
	}

	if (wantedPos.SqDistance2D(owner->pos) < Square(owner->unitDef->loadingRadius * 0.9f)) {
		CHoverAirMoveType* am = dynamic_cast<CHoverAirMoveType*>(owner->moveType);
		wantedPos.y = TransporteeWantedHeight(owner, wantedPos, transportee);

		if (am != nullptr) {
			// lower to ground
			SetGoal(wantedPos, owner->pos);

			am->SetWantedAltitude(wantedPos.y - CGround::GetHeightAboveWater(wantedPos.x, wantedPos.z));
			am->ForceHeading(owner->GetTransporteeWantedHeading(transportee));
			am->SetAllowLanding(true);
			am->maxDrift = 1.0f;

			// once at ground
			if (owner->pos.y - CGround::GetHeightAboveWater(wantedPos.x, wantedPos.z) < SQUARE_SIZE) {
				// nail it to the ground before it tries jumping up, only to land again...
				am->SetState(am->AIRCRAFT_LANDED);
				// call this so that other animations such as opening doors may be started
				owner->script->TransportDrop(transportees[0].unit, wantedPos);
				owner->DetachUnitFromAir(transportee, wantedPos);

				FinishCommand();

				if (transportees.empty()) {
					am->SetAllowLanding(true);
					owner->script->EndTransport();
					am->UpdateLanded();
				}
			}
		} else {
			// land transports
			inCommand = CMD_UNLOAD_UNIT;

			StopMove();
			owner->script->TransportDrop(transportee, wantedPos);
			owner->DetachUnitFromAir(transportee, wantedPos);

			if (transportees.empty()) {
				owner->script->EndTransport();
			}
		}
	}
}
