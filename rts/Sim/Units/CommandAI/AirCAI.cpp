/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "AirCAI.h"
#include "Game/KT1/Rules/Common/Doors.h"      // KT1 hook: patrol return (ORD-004 R8)
#include "Game/KT1/Rules/Orders/OrdersApi.h" // KT1 hook: patrol return (ORD-004 R8)
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: a formation ends its patrol and attack-move legs together (FRM-006 R10)
#include "Game/KT1/Core/Common/PerStep.h" // KT1 hook: SIM-10HZ, counts and speeds set at 30 steps a second
#include "Game/KT1/Core/Common/Rate.h" // KT1 hook: SIM-10HZ
#include "Game/KT1/Core/Orders/GuardRules.h" // KT1 hook: air guard retaliation, guard ends aboard a transport (KT1-NEXT-1317)
#include "Lua/SupComTargeting.h" // supcom
#include "Game/KT1/Core/Targeting/TargetPick.h" // KT1 hook: AutoInitiate pick
#include "Game/GameHelper.h"
#include "Game/GlobalUnsynced.h"
#include "Game/SelectedUnitsHandler.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/StrafeAirMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/EventHandler.h"
#include "System/SpringMath.h"
#include "System/Log/ILog.h"
#include "System/StringUtil.h"

#include <cassert>

#include "System/Misc/TracyDefs.h"

#define AUTO_GENERATE_ATTACK_ORDERS 1

// AirCAI is always assigned to StrafeAirMoveType aircraft
static CStrafeAirMoveType* GetStrafeAirMoveType(const CUnit* owner) {
	assert(owner->unitDef->IsAirUnit());

	if (owner->UsingScriptMoveType())
		return static_cast<CStrafeAirMoveType*>(owner->prevMoveType);

	return static_cast<CStrafeAirMoveType*>(owner->moveType);
}



// KT1 hook: ORD-004 R8, a patrol order is in the queue
static bool KT1OnPatrol(const CCommandQueue& queue) {
	for (const Command& c: queue) {
		if (c.GetID() == CMD_PATROL) return true;
	}
	return false;
}

CR_BIND_DERIVED(CAirCAI, CMobileCAI, )
CR_REG_METADATA(CAirCAI, (
	CR_MEMBER(basePos),
	CR_MEMBER(baseDir),

	CR_MEMBER(activeCommand),
	CR_MEMBER(targetAge),

	CR_MEMBER(lastPC1),
	CR_MEMBER(lastPC2),

	CR_PREALLOC(GetPreallocContainer)
))

CAirCAI::CAirCAI()
	: CMobileCAI()
	, activeCommand(0)
	, targetAge(0)
	, lastPC1(-1)
	, lastPC2(-1)
{}

CAirCAI::CAirCAI(CUnit* owner)
	: CMobileCAI(owner)
	, activeCommand(0)
	, targetAge(0)
	, lastPC1(-1)
	, lastPC2(-1)
{
	cancelDistance = 16000;

	if (owner->unitDef->canAttack) {
		SCommandDescription c;

		c.id   = CMD_AREA_ATTACK;
		c.type = CMDTYPE_ICON_AREA;

		c.action    = "areaattack";
		c.name      = "Area attack";
		c.tooltip   = c.name + ": Sets the aircraft to attack enemy units within a circle";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	basePos = owner->pos;
}

void CAirCAI::GiveCommandReal(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// take care not to allow aircraft to be ordered to move out of the map
	if ((c.GetID() != CMD_MOVE) && !AllowedCommand(c, true))
		return;

	if (c.GetID() == CMD_MOVE && c.GetNumParams() >= 3 &&
			(c.GetParam(0) < 0.0f || c.GetParam(2) < 0.0f
			 || c.GetParam(0) > (mapDims.mapx * SQUARE_SIZE)
			 || c.GetParam(2) > (mapDims.mapy * SQUARE_SIZE)))
	{
		return;
	}

	{
		CStrafeAirMoveType* airMT = GetStrafeAirMoveType(owner);

		if (c.GetID() == CMD_AUTOREPAIRLEVEL) {
			if (c.GetNumParams() == 0)
				return;

			switch ((int) c.GetParam(0)) {
				case 0: { repairBelowHealth = 0.0f; break; }
				case 1: { repairBelowHealth = 0.3f; break; }
				case 2: { repairBelowHealth = 0.5f; break; }
				case 3: { repairBelowHealth = 0.8f; break; }
				default: { /*no op*/ } break;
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

			switch ((int) c.GetParam(0)) {
				case 0: { airMT->autoLand = false; break; }
				case 1: { airMT->autoLand = true;  break; }
				default: { /*no op*/ } break;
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

	if (!(c.GetOpts() & SHIFT_KEY) && nonQueingCommands.find(c.GetID()) == nonQueingCommands.end()) {
		activeCommand = 0;
		tempOrder = false;
		abortedMove = false;   // KT1 hook: AbortNav (03-090) -- a direct order replacing the queue drops the pending abort
	}

	if (c.GetID() == CMD_AREA_ATTACK && c.GetNumParams() < 4) {
		Command c2(CMD_ATTACK, c.GetOpts());
		c2.CopyParams(c);
		CCommandAI::GiveAllowedCommand(c2);
		return;
	}

	CCommandAI::GiveAllowedCommand(c);
}

void CAirCAI::SlowUpdate()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// Commands issued may invoke SlowUpdate when paused
	if (gs->paused)
		return;

	if (!commandQue.empty() && (commandQue.front().GetTimeOut() < gs->frameNum)) {
		StopMoveAndFinishCommand();
		return;
	}

	// avoid the invalid (CStrafeAirMoveType*) cast
	if (owner->UsingScriptMoveType())
		return;


	#if (AUTO_GENERATE_ATTACK_ORDERS == 1)
	if (commandQue.empty()) {
		// queue remains empty if no target, can bail early
		if (!AirAutoGenerateTarget(GetStrafeAirMoveType(owner)))
			return;
	}
	#endif

	// FIXME: check owner->UsingScriptMoveType() and skip rest if true?
	AAirMoveType* myPlane = GetStrafeAirMoveType(owner);
	Command& c = commandQue.front();

	switch (c.GetID()) {
		case CMD_WAIT: {
			if ((myPlane->aircraftState == AAirMoveType::AIRCRAFT_FLYING) && myPlane->autoLand && !owner->unitDef->DontLand())
				StopMove();

			return;
		} break;
		case CMD_AREA_ATTACK: {
			ExecuteAreaAttack(c);
		} break;
		default: {
			CMobileCAI::Execute();
		} break;
	}
}

bool CAirCAI::AirAutoGenerateTarget(AAirMoveType* myPlane) {
	RECOIL_DETAILED_TRACY_ZONE;
	assert(commandQue.empty());
	assert(myPlane->owner == owner);

	if (owner->weapons.empty())
		return false;

	const UnitDef* ownerDef = owner->unitDef;

	const bool autoLand = !ownerDef->DontLand() && myPlane->autoLand;
	const bool autoAttack = ((owner->fireState >= FIRESTATE_FIREATWILL) && (owner->moveState != MOVESTATE_HOLDPOS));
	const bool isFlying = (myPlane->aircraftState == AAirMoveType::AIRCRAFT_FLYING);

	// float searchRadius = 500.0f * owner->moveState;
	float searchRadius = 1000.0f * owner->moveState;

	if (!ownerDef->canAttack || !autoAttack || owner->maxRange <= 0.0f)
		return false;

	// pass bogus target-id and weapon-number s.t. script knows context and can set radius
	if (!eventHandler.AllowWeaponTarget(owner->id, -1, -1, 0, &searchRadius))
		return false;

	if (isFlying && autoLand)
		StopMove();

	const CUnit* tgt = nullptr;
	const CWeapon* wpn = owner->weapons[0];

	// supcom: the game refuses every automatic target while the engine step owns this weapon and its gun holds none, so the
	// search could not give an order (SupComTargeting::GunIdle; SIM-CUTS-RANKED R-E)
	if (SupComTargeting::GunIdle(wpn))
		return false;

	// KT1 PARITY (AutoInitiateAttackCommand): when the step owns the gun, the order is the gun's own pick (its priority
	// list, layers and sight), not the nearest unit
	const int gunTarget = SupComTargeting::GunTarget(wpn);
	if (gunTarget != -2) {
		const int pick = KT1::Core::Targeting::AutoAttackPick(true, gunTarget, -1);
		tgt = (pick >= 0)? unitHandler.GetUnit(pick): nullptr;
	} else if (ownerDef->IsFighterAirUnit()) {
		tgt = CGameHelper::GetClosestEnemyAircraft(nullptr, owner->pos + owner->speed * KT1::Core::PerStep::Ahead(10.0f, GAME_SPEED), searchRadius, owner->allyteam, owner->team);
	} else {
		tgt = CGameHelper::GetClosestValidTarget(owner->pos + owner->speed * KT1::Core::PerStep::Ahead(20.0f, GAME_SPEED), searchRadius, owner->allyteam, this);
	}

	if (!IsValidTarget(tgt, const_cast<CWeapon*>(wpn)))
		return false;
	// KT1 hook: shooter-layer cap: no attack order on an aircraft in flight, which would lift a unit that takes it only while
	// down; its gun fires from where it stands
	if (ownerDef->kt1AirOnlyWhenDown && (tgt->category & CCategoryHandler::Instance()->GetCategory("air")) != 0)
		return false;
	if (!eventHandler.AllowWeaponTarget(owner->id, tgt->id, wpn->weaponNum, wpn->weaponDef->id, nullptr))
		return false;

	commandQue.push_front(Command(CMD_ATTACK, INTERNAL_ORDER, tgt->id));
	inCommand = CMD_STOP;
	return true;
}


void CAirCAI::ExecuteMove(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	float3 cmdPos = c.GetPos(0);

	AAirMoveType* myPlane = GetStrafeAirMoveType(owner);
	SetGoal(cmdPos, owner->pos);

	const CStrafeAirMoveType* airMT = (!owner->UsingScriptMoveType())? static_cast<const CStrafeAirMoveType*>(myPlane): nullptr;

	const float mtRadius    = (airMT != nullptr)? std::max(airMT->turnRadius + 2 * SQUARE_SIZE, 128.0f) : 127.0f;
	const float sqRadius    = Square(mtRadius);

	// we're either circling or will get to the target in 8 frames
	if (((owner->pos - cmdPos).SqLength2D() < sqRadius || (owner->pos + owner->speed * KT1::Core::PerStep::Ahead(8.0f, GAME_SPEED) - cmdPos).SqLength2D() < Square(127.0f))
			&& !KT1::FormationMoves::WaitsForFormation(owner))   // KT1 hook (FRM-006 R10)
		StopMoveAndFinishCommand();
}


void CAirCAI::ExecuteFight(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const UnitDef* ownerDef = owner->unitDef;

	assert(c.IsInternalOrder() || ownerDef->canFight);

	// FIXME: check owner->UsingScriptMoveType() and skip rest if true?
	AAirMoveType* myPlane = GetStrafeAirMoveType(owner);

	assert(owner == myPlane->owner);

	if (tempOrder) {
		tempOrder = false;
		inCommand = CMD_FIGHT;
	}

	if (c.GetNumParams() < 3) {
		LOG_L(L_ERROR, "[AirCAI::%s][f=%d][id=%d][#c.params=%d min=3]", __func__, gs->frameNum, owner->id, c.GetNumParams());
		return;
	}

	if (c.GetNumParams() >= 6) {
		if (inCommand == CMD_STOP)
			commandPos1 = c.GetPos(3);
	} else {
		// HACK to make sure the line (commandPos1,commandPos2) is NOT
		// rotated (only shortened) if we reach this because the previous return
		// fight command finished by the 'if((curPos-pos).SqLength2D()<(127*127)){'
		// condition, but is actually updated correctly if you click somewhere
		// outside the area close to the line (for a new command).
		commandPos1 = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

		if ((owner->pos - commandPos1).SqLength2D() > Square(150.0f))
			commandPos1 = owner->pos;
	}

	float3 goalPos = c.GetPos(0);

	if (inCommand == CMD_STOP) {
		inCommand = CMD_FIGHT;
		commandPos2 = goalPos;
	}
	if (c.GetNumParams() >= 6)
		goalPos = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

	// CMD_FIGHT is pretty useless if !canAttack, but we try to honour the modders wishes anyway...
	if ((owner->fireState >= FIRESTATE_FIREATWILL) && (owner->moveState != MOVESTATE_HOLDPOS) && (owner->maxRange > 0.0f) && ownerDef->canAttack) {
		CUnit* enemy = nullptr;
		// KT1 hook: RR-9 a patrol looks round the aircraft itself, as far as its own scan radius (the original GuardScanRadius)
		const float kt1Scan = KT1OnPatrol(commandQue) ? KT1::Orders::GuardScanOf(KT1::Doors::Now(), ownerDef->id) : 0.0f;

		if (kt1Scan <= 0.0f && ownerDef->IsFighterAirUnit() && !ownerDef->kt1AirOnlyWhenDown) {   // KT1 hook: no aircraft from flight
			const float3 ofs = owner->speed * KT1::Core::PerStep::Ahead(10.0f, GAME_SPEED);
			const float3 pos = ClosestPointOnLine(commandPos1, commandPos2, owner->pos + ofs);

			enemy = CGameHelper::GetClosestEnemyAircraft(nullptr, pos, 1000.0f * owner->moveState, owner->allyteam, owner->team);
		}

		if (IsValidTarget(enemy, nullptr) && (owner->moveState != MOVESTATE_MANEUVER || LinePointDist(commandPos1, commandPos2, enemy->pos) < 1000)) {
			// make the attack-command inherit <c>'s options
			// (if <c> is internal, then so are the attacks)
			//
			// this is needed because CWeapon code will not
			// fire on "internal" targets if the weapon has
			// noAutoTarget set (although the <enemy> CUnit*
			// is technically not a user-target, we treat it
			// as such) even when explicitly told to fight
			commandQue.push_front(Command(CMD_ATTACK, c.GetOpts(), enemy->id));

			tempOrder = true;
			inCommand = CMD_STOP;

			if (lastPC1 != gs->frameNum) { // avoid infinite loops
				lastPC1 = gs->frameNum;
				SlowUpdate();
			}

			return;
		}

		{
			const float3 ofs = owner->speed * KT1::Core::PerStep::Ahead(20.0f, GAME_SPEED);
			const float3 pos = kt1Scan > 0.0f ? owner->pos : ClosestPointOnLine(commandPos1, commandPos2, owner->pos + ofs);

			if ((enemy = CGameHelper::GetClosestValidTarget(pos, kt1Scan > 0.0f ? kt1Scan : 500.0f * owner->moveState, owner->allyteam, this, kt1Scan > 0.0f)) != nullptr) {   // KT1 hook: RR-21
				// KT1 hook: ORD-004 v6 R8, a patrolling aircraft goes on to its next patrol point after the fight
				if (!(KT1::Orders::PatrolGoesOn(KT1::Doors::Now()) && KT1OnPatrol(commandQue)))
					PushOrUpdateReturnFight();

				// make the attack-command inherit <c>'s options
				commandQue.push_front(Command(CMD_ATTACK, c.GetOpts(), enemy->id));

				tempOrder = true;
				inCommand = CMD_STOP;

				// avoid infinite loops (?)
				if (lastPC2 != gs->frameNum) {
					lastPC2 = gs->frameNum;
					SlowUpdate();
				}
				return;
			}
		}
	}

	ExecuteMove(c);
}

void CAirCAI::ExecuteAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canAttack);
	targetAge++;

	// KT1 hook: port 17-074, a coordinated attack holds its fire and its place until the linked attacks are reached
	if (c.GetID() == CMD_ATTACK && inCommand != CMD_ATTACK && !tempOrder && !c.IsInternalOrder() && KT1::Orders::AttackWaits(owner->id, c.GetTag()))
		return;

	if (KT1GhostOver())   // KT1 hook: IN2
		return;

	// KT1 hook: RR-21, a patrolling aircraft follows its target up to its own return radius from where it left its route
	bool kt1Patrol = false;
	if (KT1ChaseOver(c, kt1Patrol)) {
		owner->DropCurrentAttackTarget();
		StopMoveAndFinishCommand();
		return;
	}
	if (!kt1Patrol && tempOrder && owner->moveState == MOVESTATE_MANEUVER) {
		// limit how far away we fly
		if (orderTarget && LinePointDist(commandPos1, commandPos2, orderTarget->pos) > 1500) {
			owner->DropCurrentAttackTarget();
			StopMoveAndFinishCommand();
			return;
		}
	}

	if (inCommand == CMD_ATTACK) {
		if (c.GetNumParams() >= 3 && KT1GroundTriesDone(c)) {   // KT1 PARITY:MOVE-ATK-1 planes too
			kt1GroundDone = true;
			StopMoveAndFinishCommand();
			return;
		}
		if (targetDied || (c.GetNumParams() == 1 && !KT1FollowsLost(orderTarget) && UpdateTargetLostTimer(int(c.GetParam(0))) == 0)) {
			StopMoveAndFinishCommand();
			return;
		}
		if (orderTarget != nullptr) {
			if (SkipCrashingTarget(orderTarget)) {
				owner->DropCurrentAttackTarget();
				StopMoveAndFinishCommand();
				return;
			}
			if (!(c.GetOpts() & ALT_KEY) && SkipParalyzeTarget(orderTarget)) {
				owner->DropCurrentAttackTarget();
				StopMoveAndFinishCommand();
				return;
			}
		}
	} else {
		targetAge = 0;

		if (c.GetNumParams() == 1) {
			CUnit* targetUnit = unitHandler.GetUnit(c.GetParam(0));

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

			SetGoal(targetUnit->pos, owner->pos, cancelDistance);
			SetOrderTarget(targetUnit);
			if (tempOrder || c.IsInternalOrder()) KT1Takes(c); // KT1 hook IN2: its next pass is a plain order
			owner->AttackUnit(targetUnit, !c.IsInternalOrder(), false);
			kt1LeftRoute = owner->pos;   // KT1 hook: RR-21

			inCommand = CMD_ATTACK;
		} else {
			SetGoal(c.GetPos(0), owner->pos, cancelDistance);
			owner->AttackGround(c.GetPos(0), !c.IsInternalOrder(), false);

			inCommand = CMD_ATTACK;
		}
	}
}

void CAirCAI::ExecuteAreaAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canAttack);

	// FIXME: check owner->UsingScriptMoveType() and skip rest if true?
	AAirMoveType* myPlane = GetStrafeAirMoveType(owner);

	if (targetDied) {
		targetDied = false;
		inCommand = CMD_STOP;
	}

	const float3& pos = c.GetPos(0);
	const float radius = c.GetParam(3);

	if (inCommand == CMD_ATTACK) {
		if (myPlane->aircraftState == AAirMoveType::AIRCRAFT_LANDED)
			inCommand = CMD_STOP;

		if (orderTarget && orderTarget->pos.SqDistance2D(pos) > Square(radius)) {
			// target wandered out of the attack-area
			SetOrderTarget(nullptr);
			SelectNewAreaAttackTargetOrPos(c);
		}
	} else {
		if (myPlane->aircraftState != AAirMoveType::AIRCRAFT_LANDED) {
			inCommand = CMD_ATTACK;

			SelectNewAreaAttackTargetOrPos(c);
		}
	}
}

void CAirCAI::ExecuteGuard(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canGuard);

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

	const bool pushAttackCommand =
		(owner->maxRange > 0.0f) &&
		owner->unitDef->canAttack &&
		owner->fireState > FIRESTATE_HOLDFIRE &&   // KT1 hook: OR7, on hold fire a guard takes no enemy
		KT1::Core::Orders::RecentAttack(guardee->lastAttackFrame, gs->frameNum, KT1::Core::Rate::Of30(40, GAME_SPEED)) &&   // KT1 hook: was reversed
		IsValidTarget(guardee->lastAttacker, nullptr) &&
		!KT1::Orders::GuardWalksBack(KT1::Doors::Now(), owner->id, guardee->id);   // KT1 hook: IN2, back beside its charge first

	if (pushAttackCommand) {
		commandQue.push_front(Command(CMD_ATTACK, c.GetOpts() | INTERNAL_ORDER, guardee->lastAttacker->id));
		SlowUpdate();
	} else if (!KT1::Orders::HasGuardRing(KT1::Doors::Now(), owner->id, guardee->id)) {   // KT1 hook: IN2, the orders rule flies it to its slot
		Command c2(CMD_MOVE, c.GetOpts() | INTERNAL_ORDER);
		c2.SetTimeOut(gs->frameNum + KT1::Core::Rate::Of30(60, GAME_SPEED));

		if (guardee->pos.IsInBounds()) {
			c2.PushPos(guardee->pos);
		} else {
			c2.PushPos(guardee->pos.cClampInBounds());
		}

		commandQue.push_front(c2);
	}
}

int CAirCAI::GetDefaultCmd(const CUnit* pointed, const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (pointed != nullptr) {
		if (!teamHandler.Ally(gu->myAllyTeam, pointed->allyteam)) {
			if (owner->unitDef->canAttack)
				return CMD_ATTACK;

		} else {
			if (owner->unitDef->canGuard)
				return CMD_GUARD;
		}
	}

	return CMD_MOVE;
}

bool CAirCAI::IsValidTarget(const CUnit* enemy, CWeapon* weapon) const {
	if (!CMobileCAI::IsValidTarget(enemy, weapon))
		return false;
	if (SkipCrashingTarget(enemy))
		return false;
	return (GetStrafeAirMoveType(owner)->isFighter || !enemy->unitDef->canfly);
}



void CAirCAI::FinishCommand()
{
	RECOIL_DETAILED_TRACY_ZONE;
	targetAge = 0;
	CCommandAI::FinishCommand();
}

void CAirCAI::BuggerOff(const float3& pos, float radius)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->UsingScriptMoveType()) {
		static_cast<AAirMoveType*>(owner->moveType)->Takeoff();
	} else {
		CMobileCAI::BuggerOff(pos, radius);
	}
}


bool CAirCAI::SelectNewAreaAttackTargetOrPos(const Command& ac)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(ac.GetID() == CMD_AREA_ATTACK);

	if (ac.GetID() != CMD_AREA_ATTACK)
		return false;

	const float3& pos = ac.GetPos(0);
	const float radius = ac.GetParam(3);

	auto& targetIDs = helper->targetUnitIDs;

	if (CGameHelper::GetEnemyUnits(pos, radius, owner->allyteam, targetIDs) == 0) {
		float3 attackPos = pos + (gsRNG.NextVector() * radius);
		attackPos.y = CGround::GetHeightAboveWater(attackPos.x, attackPos.z);

		owner->AttackGround(attackPos, !ac.IsInternalOrder(), false);
		SetGoal(attackPos, owner->pos);
	} else {
		const unsigned int unitIdx = gsRNG.NextInt(targetIDs.size()); // [0, size - 1]
		const unsigned int unitID = targetIDs[unitIdx];

		CUnit* targetUnit = unitHandler.GetUnitUnsafe(unitID);

		SetOrderTarget(targetUnit);
		owner->AttackUnit(targetUnit, !ac.IsInternalOrder(), false);
		SetGoal(targetUnit->pos, owner->pos);
	}

	return true;
}

