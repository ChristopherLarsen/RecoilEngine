/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "CommandAI.h"

#include <algorithm>

#include "BuilderCAI.h"
#include "FactoryCAI.h"
#include "ExternalAI/EngineOutHandler.h"
#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Game/GameHelper.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/WaitCommandsAI.h"
#include "Map/Ground.h"
#include "Map/MapDamage.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/BuildInfo.h"
#include "Game/KT1/Core/Orders/LostContact.h" // KT1 hook: IN2 an attack whose target is gone
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h" // KT1 hook: IN2 the ghost of a structure
#include "Game/KT1/Core/OrderGeom/PlayersOrder.h" // KT1 hook: UI-156 the marks of orders
#include "Game/KT1/Core/Orders/PatrolInsert.h"
#include "Game/KT1/Core/Orders/PatrolStart.h"
#include "Game/KT1/Core/Orders/GroundAttack.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: kt1orderspread
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Orders/WorkOrder.h" // KT1 hook: DS-000042
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h" // KT1 hook: IN2 false contacts
#include "Game/KT1/Core/HudBuild/RepeatSelect.h" // KT1 hook: repeat on the first selection, once
#include "Game/KT1/Core/Orders/QueueHandling.h" // KT1 hook: DS-000148
#include "Game/KT1/Core/Orders/QueueRemoval.h" // KT1 hook: 11-026, 11-028
#include "Game/KT1/Core/Orders/GuardAdmit.h" // KT1 hook: DS-000061, DS-000183
#include "Game/KT1/Core/Orders/PauseKeep.h" // KT1 hook: DS-000086
#include "Game/KT1/Core/SubDive/LayerTarget.h" // KT1 hook: DS-000162
#include "Game/KT1/Rules/Exp/ExpApi.h"   // KT1 hook: SPC-015 mobile factory products
#include "Sim/Units/QueuedBuildOverlap.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/EventHandler.h"
#include "System/SpringMath.h"
#include "System/Log/ILog.h"
#include "System/SafeUtil.h"
#include "System/StringUtil.h"
#include "System/creg/STL_Set.h"
#include "System/creg/STL_Deque.h"
#include <assert.h>

#include "System/Misc/TracyDefs.h"
#include "Game/KT1/Host/StepCosts.h" // KT1 hook: the parts of an order
#include "Game/KT1/Core/HudUnitPanel/OrderStamp.h" // KT1 item 7: the HUD redraws on an order

// number of SlowUpdate calls that a target (unit) must
// be out of radar (and hence LOS) contact before it is
// considered 'lost' and invalid (for attack orders etc)
//
// historically this value was 120, which meant that it
// took (120 * UNIT_SLOWUPDATE_RATE) / GAME_SPEED == 64
// seconds (!) before eg. aircraft would stop tracking a
// target that cloaked after flying over it --> obviously
// unreasonable
static const int TARGET_LOST_TIMER = 4;
static const float COMMAND_CANCEL_DIST = 17.0f;

void CCommandAI::InitCommandDescriptionCache() { commandDescriptionCache.Init(); }
void CCommandAI::KillCommandDescriptionCache() { commandDescriptionCache.Kill(); }

CR_BIND(CCommandQueue, )
CR_REG_METADATA(CCommandQueue, (
	CR_MEMBER(queue),
	CR_MEMBER(queueType),
	CR_MEMBER(tagCounter)
))

CR_BIND_DERIVED(CCommandAI, CObject, )
CR_REG_METADATA(CCommandAI, (
	CR_MEMBER(stockpileWeapon),

	CR_MEMBER(possibleCommands),
	CR_MEMBER(nonQueingCommands),
	CR_MEMBER(commandQue),
	CR_MEMBER(lastUserCommand),
	CR_MEMBER(lastFinishCommand),
	CR_MEMBER(finishCommandBudget),

	CR_MEMBER(owner),

	CR_MEMBER(orderTarget),
	CR_MEMBER(targetDied),
	CR_MEMBER(repeatOrders),
	CR_IGNORED(kt1RemovingFront),
	CR_IGNORED(kt1GroundDone),
	CR_MEMBER(lastSelectedCommandPage),
	CR_MEMBER(kt1GroundShots),
	CR_MEMBER(kt1GroundShotsTag),
	CR_MEMBER(kt1PickedTarget),
	CR_MEMBER(kt1PickedTag),
	CR_MEMBER(inCommand),
	CR_MEMBER(commandDeathDependences),
	CR_MEMBER(targetLostTimer),

	CR_PREALLOC(GetPreallocContainer)
))

CCommandAI::CCommandAI():
	stockpileWeapon(0),
	lastUserCommand(-1000),
	lastFinishCommand(0),
	finishCommandBudget(0),
	owner(NULL),
	orderTarget(0),
	targetDied(false),
	inCommand(CMD_STOP),
	repeatOrders(false),
	lastSelectedCommandPage(0),
	targetLostTimer(TARGET_LOST_TIMER)
{}

CCommandAI::CCommandAI(CUnit* owner):
	stockpileWeapon(0),
	lastUserCommand(-1000),
	lastFinishCommand(0),
	finishCommandBudget(0),
	owner(owner),
	orderTarget(0),
	targetDied(false),
	inCommand(CMD_STOP),
	repeatOrders(false),
	lastSelectedCommandPage(0),
	targetLostTimer(TARGET_LOST_TIMER)
{
	{
		SCommandDescription c;

		c.id   = CMD_STOP;
		c.type = CMDTYPE_ICON;

		c.action    = "stop";
		c.name      = "Stop";
		c.tooltip   = c.name + ": Cancel the units current actions";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (IsAttackCapable()) {
		SCommandDescription c;

		c.id   = CMD_ATTACK;
		c.type = CMDTYPE_ICON_UNIT_OR_MAP;

		c.action    = "attack";
		c.name      = "Attack";
		c.tooltip   = c.name + ": Attacks a unit or a position on the ground";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canManualFire) {
		SCommandDescription c;

		c.id   = CMD_MANUALFIRE;
		c.type = CMDTYPE_ICON_MAP;

		c.action    = "manualfire";
		c.name      = "ManualFire";
		c.tooltip   = c.name + ": Attacks with manually-fired weapon";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	{
		SCommandDescription c;

		c.id   = CMD_WAIT;
		c.type = CMDTYPE_ICON;

		c.action    = "wait";
		c.name      = "Wait";
		c.tooltip   = c.name + ": Tells the unit to wait processing its command-queue";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	{
		SCommandDescription c;

		c.id   = CMD_TIMEWAIT;
		c.type = CMDTYPE_NUMBER;

		c.action    = "timewait";
		c.name      = "TimeWait";
		c.tooltip   = c.name + ": Wait for a period of time before continuing";
		c.mouseicon = c.name;

		c.params.push_back("1");  // min
		c.params.push_back("60"); // max

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	{
		SCommandDescription c;

		// only for games with 2 ally teams  --  checked later
		c.id   = CMD_DEATHWAIT;
		c.type = CMDTYPE_ICON_UNIT_OR_RECTANGLE;

		c.action    = "deathwait";
		c.name      = "DeathWait";
		c.tooltip   = c.name + ": Wait until units die before continuing";
		c.mouseicon = c.name;

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	{
		SCommandDescription c;

		c.id   = CMD_SQUADWAIT;
		c.type = CMDTYPE_NUMBER;

		c.action    = "squadwait";
		c.name      = "SquadWait";
		c.tooltip   = c.name + ": Wait for a number of units to arrive before continuing";
		c.mouseicon = c.name;

		c.params.push_back("2");   // min
		c.params.push_back("100"); // max

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	{
		SCommandDescription c;

		c.id   = CMD_GATHERWAIT;
		c.type = CMDTYPE_ICON;

		c.action    = "gatherwait";
		c.name      = "GatherWait";
		c.tooltip   = c.name + ": Wait until all units arrive before continuing";
		c.mouseicon = c.name;

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canSelfD) {
		SCommandDescription c;

		c.id   = CMD_SELFD;
		c.type = CMDTYPE_ICON;

		c.action    = "selfd";
		c.name      = "SelfD";
		c.tooltip   = c.name + ": Tells the unit to self destruct";
		c.mouseicon = c.name;

		c.hidden = true;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (CanChangeFireState()) {
		SCommandDescription c;

		c.id   = CMD_FIRE_STATE;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "firestate";
		c.name      = "Fire state";
		c.tooltip   = c.name + ": Sets under what conditions an\nunit will start to fire at enemy units\nwithout an explicit attack order";
		c.mouseicon = c.name;

		c.params.push_back(IntToString(FIRESTATE_FIREATWILL));
		c.params.push_back("Hold fire");
		c.params.push_back("Return fire");
		c.params.push_back("Fire at will");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canmove || owner->unitDef->builder) {
		SCommandDescription c;

		c.id   = CMD_MOVE_STATE;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "movestate";
		c.name      = "Move state";
		c.tooltip   = c.name + ": Sets how far out of its way\nan unit will move to attack enemies";
		c.mouseicon = c.name;

		c.params.push_back(IntToString(MOVESTATE_MANEUVER));
		c.params.push_back("Hold pos");
		c.params.push_back("Maneuver");
		c.params.push_back("Roam");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	} else {
		owner->moveState = MOVESTATE_HOLDPOS;
	}

	if (owner->unitDef->canRepeat) {
		SCommandDescription c;

		c.id   = CMD_REPEAT;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "repeat";
		c.name      = "Repeat";
		c.tooltip   = c.name + ": If on, the unit will continuously\npush finished orders to the end of its\norder queue";
		c.mouseicon = c.name;

		c.params.push_back("0");
		c.params.push_back("Repeat off");
		c.params.push_back("Repeat on");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->highTrajectoryType > 1) {
		SCommandDescription c;

		c.id   = CMD_TRAJECTORY;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "trajectory";
		c.name      = "Trajectory";
		c.tooltip   = c.name + ": If set to high, weapons that\nsupport it will try to fire in a higher\ntrajectory than usual (experimental)";
		c.mouseicon = c.name;

		c.params.push_back("0");
		c.params.push_back("Low traj");
		c.params.push_back("High traj");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->onoffable) {
		SCommandDescription c;

		c.id   = CMD_ONOFF;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "onoff";
		c.name      = "Active state";
		c.tooltip   = c.name + ": Sets the active state of the unit to on or off";
		c.mouseicon = c.name;

		c.params.push_back(IntToString(owner->unitDef->activateWhenBuilt, "%d"));
		c.params.push_back(" Off ");
		c.params.push_back(" On ");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canCloak) {
		SCommandDescription c;

		c.id   = CMD_CLOAK;
		c.type = CMDTYPE_ICON_MODE;

		c.action    = "cloak";
		c.name      = "Cloak state";
		c.tooltip   = c.name + ": Sets whether the unit is cloaked or not";
		c.mouseicon = c.name;

		c.params.push_back(IntToString(owner->unitDef->startCloaked, "%d"));
		c.params.push_back("UnCloaked");
		c.params.push_back("Cloaked");

		c.hidden   = false;
		c.queueing = false;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	UpdateNonQueueingCommands();
}

CCommandAI::~CCommandAI()
{
	SetOrderTarget(nullptr);
	ClearCommandDependencies();
	commandDescriptionCache.DecRef(possibleCommands);
}


void CCommandAI::UpdateCommandDescription(unsigned int cmdDescIdx, const Command& cmd) {
	RECOIL_DETAILED_TRACY_ZONE;
	SCommandDescription cd = *possibleCommands[cmdDescIdx];
	cd.params[0] = IntToString(int(cmd.GetParam(0)), "%d");
	commandDescriptionCache.DecRef(*possibleCommands[cmdDescIdx]);
	possibleCommands[cmdDescIdx] = commandDescriptionCache.GetPtr(std::move(cd));
}

void CCommandAI::UpdateCommandDescription(unsigned int cmdDescIdx, SCommandDescription&& modCmdDesc) {
	RECOIL_DETAILED_TRACY_ZONE;
	const SCommandDescription* curCmdDesc = possibleCommands[cmdDescIdx];

	// modCmdDesc should be a modified copy of curCmdDesc
	assert(&modCmdDesc != curCmdDesc);

	// erase in case we do not want it to be non-queueing anymore
	if (!curCmdDesc->queueing)
		nonQueingCommands.erase(curCmdDesc->id);

	const bool boUpdate = (curCmdDesc->id != modCmdDesc.id);

	if (boUpdate)
		HandleBuildOptionRemoval(curCmdDesc->id);

	// re-insert otherwise (possibly with a different cmdID!)
	if (!modCmdDesc.queueing)
		nonQueingCommands.insert(modCmdDesc.id);

	commandDescriptionCache.DecRef(*curCmdDesc);

	// update
	possibleCommands[cmdDescIdx] = commandDescriptionCache.GetPtr(std::move(modCmdDesc));

	if (boUpdate)
		HandleBuildOptionInsertion(possibleCommands[cmdDescIdx]->id);

	selectedUnitsHandler.PossibleCommandChange(owner);
}

void CCommandAI::InsertCommandDescription(unsigned int cmdDescIdx, SCommandDescription&& cmdDesc)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const SCommandDescription* cmdDescPtr = commandDescriptionCache.GetPtr(std::move(cmdDesc));

	if (cmdDescIdx >= possibleCommands.size()) {
		possibleCommands.push_back(cmdDescPtr);
	} else {
		// preserve order
		possibleCommands.insert(possibleCommands.begin() + cmdDescIdx, cmdDescPtr);
	}

	HandleBuildOptionInsertion(cmdDescPtr->id);

	// NB: cmdDesc is moved into cache, but id remains valid
	if (!cmdDesc.queueing)
		nonQueingCommands.insert(cmdDesc.id);

	selectedUnitsHandler.PossibleCommandChange(owner);
}

bool CCommandAI::RemoveCommandDescription(unsigned int cmdDescIdx)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (cmdDescIdx >= possibleCommands.size())
		return false;

	const auto* cmdDescPtr = possibleCommands[cmdDescIdx];

	HandleBuildOptionRemoval(cmdDescPtr->id);

	if (!cmdDescPtr->queueing)
		nonQueingCommands.erase(cmdDescPtr->id);

	commandDescriptionCache.DecRef(*cmdDescPtr);
	// preserve order
	possibleCommands.erase(possibleCommands.begin() + cmdDescIdx);
	selectedUnitsHandler.PossibleCommandChange(owner);
	return true;
}


void CCommandAI::UpdateNonQueueingCommands()
{
	RECOIL_DETAILED_TRACY_ZONE;
	nonQueingCommands.clear();

	for (const SCommandDescription* cmdDesc: possibleCommands) {
		if (!cmdDesc->queueing) {
			nonQueingCommands.insert(cmdDesc->id);
		}
	}
}


void CCommandAI::ClearCommandDependencies() {
	RECOIL_DETAILED_TRACY_ZONE;
	while (!commandDeathDependences.empty()) {
		DeleteDeathDependence(*commandDeathDependences.begin(), DEPENDENCE_COMMANDQUE);
	}
}

void CCommandAI::AddCommandDependency(const Command& c) {
	RECOIL_DETAILED_TRACY_ZONE;
	int cpos;

	if (!c.IsObjectCommand(cpos))
		return;

	const int refId = c.GetParam(cpos);

	CObject* ref = (refId < unitHandler.MaxUnits()) ?
		static_cast<CObject*>(unitHandler.GetUnit(refId)) :
		static_cast<CObject*>(featureHandler.GetFeature(refId - unitHandler.MaxUnits()));

	if (ref == nullptr)
		return;

	AddDeathDependence(ref, DEPENDENCE_COMMANDQUE);
}


bool CCommandAI::HandleBuildOptionInsertion(int cmdId)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (cmdId >= 0)
		return false;

	if (auto* bcai = dynamic_cast<CBuilderCAI*>(this); bcai != nullptr)
		bcai->buildOptions.emplace(cmdId);
	else if (auto* fcai = dynamic_cast<CFactoryCAI*>(this); fcai != nullptr)
		fcai->buildOptions.emplace(cmdId, 0);

	return true;
}

bool CCommandAI::HandleBuildOptionRemoval(int cmdId)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (cmdId >= 0)
		return false;

	if (auto* bcai = dynamic_cast<CBuilderCAI*>(this); bcai != nullptr) {
		// clear the removed unitDef from the construction queue
		for (size_t i = 0; i < bcai->commandQue.size(); /*NOOP*/) {
			if (const auto& q = bcai->commandQue[i]; q.GetID() == cmdId)
				bcai->commandQue.erase(commandQue.begin() + i);
			else
				++i;
		}
		bcai->buildOptions.erase(cmdId);
	}
	else if (auto* fcai = dynamic_cast<CFactoryCAI*>(this); fcai != nullptr) {
		// clear the removed unitDef from the construction queue
		for (size_t i = 0; i < fcai->commandQue.size(); /*NOOP*/) {
			if (const auto& q = fcai->commandQue[i]; q.GetID() == cmdId)
				fcai->commandQue.erase(commandQue.begin() + i);
			else
				++i;
		}
		fcai->buildOptions.erase(cmdId);
	}

	return true;
}

bool CCommandAI::IsAttackCapable() const
{
	return (owner->unitDef->CanAttack());
}



static inline const CUnit* GetCommandUnit(const Command& c, int idx) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (idx >= c.GetNumParams())
		return nullptr;

	if (c.IsAreaCommand())
		return nullptr;

	return (unitHandler.GetUnit(c.GetParam(idx)));
}

static inline bool IsCommandInMap(const Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (c.GetNumParams() < 3)
		return true;

	float3 pos;

	// TODO: other commands for which pos is not stored in params[0..2]?
	switch (c.GetID()) {
		case CMD_CAPTURE: { pos = c.GetPos(1 * (c.GetNumParams() == 5)); } break;
		case CMD_RECLAIM: { pos = c.GetPos(1 * (c.GetNumParams() == 5)); } break;
		case CMD_REPAIR : { pos = c.GetPos(1 * (c.GetNumParams() == 5)); } break;
		default         : { pos = c.GetPos(0                          ); } break;
	}

	if (pos.IsInBounds())
		return true;

	LOG_L(L_DEBUG, "[%s] dropped command %d (x:%f y:%f z:%f)", __func__, c.GetID(), pos.x, pos.y, pos.z);
	return false;
}

static inline bool AdjustGroundAttackCommand(const Command& c, bool fromSynced, bool aiOrder)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (c.GetNumParams() < 3)
		return false;
	if (aiOrder)
		return false;

	const float3 cPos = c.GetPos(0);

	#if 0
	// check if attack-ground is really attack-ground
	//
	// NOTE:
	//     problematic if command contains value from UHM
	//     but is evaluated in synced context against SHM
	//     after roundtrip (when UHM and SHM differ a lot)
	//
	//     instead just clamp the elevation, which creates
	//     fewer issues overall (eg. artillery force-firing
	//     at positions outside LOS where UHM and SHM do not
	//     match will not be broken)
	//
	if (math::fabs(cPos.y - gHeight) > SQUARE_SIZE) {
		return false;
	}
	#else
	// FIXME: is fromSynced really sync-safe???
	// NOTE:
	//   uses gHeight = min(cPos.y, GetHeightAboveWater) instead
	//   of gHeight = GetHeightReal because GuiTraceRay can stop
	//   at water surface, so the attack-position would be moved
	//   UNDERWATER and cause ground-attack orders to fail (this
	//   SHOULD no longer happen, Weapon::AdjustTargetPosToWater
	//   always forcibly adjusts positions to respect waterWeapon
	//   now)
	//
	Command& cc = const_cast<Command&>(c);

	cc.SetParam(1, std::min(cPos.y, CGround::GetHeightAboveWater(cPos.x, cPos.z, true || fromSynced)));
	// cc.SetParam(1, CGround::GetHeightReal(cPos.x, cPos.z, true || fromSynced));

	return true;
	#endif
}



bool CCommandAI::AllowedCommand(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int cmdID = c.GetID();

	// TODO check if the command is in the map first, for more commands
	switch (cmdID) {
		case CMD_MOVE:
		case CMD_AREA_ATTACK:
		case CMD_RECLAIM:
		case CMD_REPAIR:
		case CMD_RESURRECT:
		case CMD_PATROL:
		case CMD_RESTORE:
		case CMD_FIGHT:
		case CMD_MANUALFIRE:
		case CMD_UNLOAD_UNIT:
		case CMD_UNLOAD_UNITS: {
			if (!IsCommandInMap(c))
				return false;

		} break;

		default: {
			// build commands
			if (cmdID < 0) {
				if (!IsCommandInMap(c))
					return false;

				const CBuilderCAI* bcai = dynamic_cast<const CBuilderCAI*>(this);
				const CFactoryCAI* fcai = dynamic_cast<const CFactoryCAI*>(this);

				// non-builders cannot ever execute these
				// we can get here if a factory is selected along with the
				// unit it is currently building and a build-order is given
				// to the former
				if (fcai == nullptr && bcai == nullptr)
					return false;

				// {Builder,Factory}CAI::GiveCommandReal (should) handle the
				// case where buildOptions.find(cmdID) == buildOptions.end()
			}
		} break;
	}


	const UnitDef* ud = owner->unitDef;
	// AI's may issue attack-ground orders that are not on the ground
	const std::vector<uint8_t>& teamAIs = skirmishAIHandler.GetSkirmishAIsInTeam(owner->team);

	const bool npOrder = (c.GetNumParams() == 0); // no-param
	const bool aiOrder = !teamAIs.empty(); // assume no sharing with AI

	switch (cmdID) {
		case CMD_MANUALFIRE: {
			if (!ud->canManualFire)
				return false;
		} // fall through

		case CMD_ATTACK: {
			if (!IsAttackCapable())
				return false;

			if (c.GetNumParams() == 1) {
				const CUnit* attackee = GetCommandUnit(c, 0);

				if (attackee == nullptr)
					return false;
			} else {
				const bool isGroundTargeted = (c.GetNumParams() > 3 && c.GetParam(3) == 0)
							      || c.GetNumParams() == 3;
				if (isGroundTargeted && !IsCommandInMap(c))
					return false; // don't allow direct ground attack out of map

				// KT1 hook: DS-000162, a unit whose weapons take aircraft only gets no ground attack
				const unsigned int air = CCategoryHandler::Instance()->GetCategory("air");
				if (isGroundTargeted && !ud->canKamikaze && !KT1::Core::SubDive::GroundOrderAllowed(owner->weapons,
				    [&](const CWeapon* w) { return !w->weaponDef->isShield && w->weaponDef->interceptor == 0
					&& (!ud->canManualFire || w->weaponDef->manualfire == (cmdID == CMD_MANUALFIRE)); },
				    [&](const CWeapon* w) { return KT1::Core::SubDive::GroundPointAllowed(w->onlyTargetCategory, air, w->weaponDef->kt1NoGroundTarget); }))
					return false;

				AdjustGroundAttackCommand(c, fromSynced, aiOrder);
			}
		} break;

		case CMD_MOVE: {
			if (!ud->canmove)
				return false;
		} break;
		case CMD_FIGHT: {
			if (!ud->canFight)
				return false;
		} break;
		case CMD_GUARD: {
			if (!ud->canGuard)
				return false;
			// KT1 hook: DS-000061, refuse self and reciprocal Guard before the queue is touched.
			if (c.GetNumParams() == 1) {
				const CUnit* target = unitHandler.GetUnit(c.GetParam(0));
				if (target != nullptr && target->commandAI != nullptr &&
				    !KT1::Core::Orders::GuardAdmits(owner->id, target->id, target->commandAI->commandQue,
					[](const Command& o) { return (o.GetOpts() & INTERNAL_ORDER) != 0; },
					[](const Command& o) { return (o.GetID() == CMD_GUARD && o.GetNumParams() >= 1) ? (int)o.GetParam(0) : -1; }))
					return false;
				// KT1 hook: DS-000183, a factory guards factories only; the refused order leaves its queue alone.
				const auto isFactory = [](const UnitDef* def) {
					const auto it = def->customParams.find("eco_code");
					return KT1::Core::Orders::GuardFactory(def->IsFactoryUnit(), it != def->customParams.end() ? it->second : def->name);
				};
				if (!KT1::Core::Orders::FactoryGuardAdmits(isFactory(ud), target != nullptr, target != nullptr && isFactory(target->unitDef)))
					return false;
				// KT1 hook: OR2c, two factories with no unit in common.
				if (target != nullptr && isFactory(ud) && !KT1::Core::Orders::SharesBuild(ud->buildOptions, target->unitDef->buildOptions))
					return false;
			}
		} break;

		case CMD_PATROL: {
			if (!ud->canPatrol)
				return false;
		} break;

		case CMD_CAPTURE: {
			const CUnit* capturee = GetCommandUnit(c, 0);

			if (!ud->canCapture)
				return false;
			if (capturee != nullptr && !capturee->pos.IsInBounds())
				return false;
		} break;

		case CMD_RECLAIM: {
			const CUnit* reclaimeeUnit = GetCommandUnit(c, 0);
			const CFeature* reclaimeeFeature = nullptr;

			if (c.IsAreaCommand())
				return true;
			if (!ud->canReclaim)
				return false;

			if (reclaimeeUnit != nullptr) {
				if (!reclaimeeUnit->isReclaimable)
					return false;
				if (!reclaimeeUnit->AllowedReclaim(owner))
					return false;
				if (!reclaimeeUnit->pos.IsInBounds())
					return false;
			} else {
				const unsigned int reclaimeeFeatureID = (!npOrder)? c.GetParam(0): 0;

				if (reclaimeeFeatureID >= unitHandler.MaxUnits()) {
					reclaimeeFeature = featureHandler.GetFeature(reclaimeeFeatureID - unitHandler.MaxUnits());

					if (reclaimeeFeature != nullptr && !reclaimeeFeature->isReclaimable)
						return false;
				}
			}
		} break;

		case CMD_RESTORE: {
			if (!ud->canRestore || mapDamage->Disabled())
				return false;
		} break;

		case CMD_RESURRECT: {
			if (!ud->canResurrect)
				return false;
		} break;

		case CMD_REPAIR: {
			const CUnit* repairee = GetCommandUnit(c, 0);

			if (!ud->canRepair && !ud->canAssist)
				return false;

			if (repairee != nullptr && !repairee->pos.IsInBounds())
				return false;
			if (repairee != nullptr && ((repairee->beingBuilt && !ud->canAssist) || (!repairee->beingBuilt && !ud->canRepair)))
				return false;
		} break;
	}


	if (cmdID == CMD_FIRE_STATE && (npOrder || !CanChangeFireState()))
		return false;
	if (cmdID == CMD_MOVE_STATE && (npOrder || (!ud->canmove && !ud->builder)))
		return false;

	if (cmdID == CMD_REPEAT && (npOrder || !ud->canRepeat || ((int)c.GetParam(0) % 2) != (int)c.GetParam(0)/* only 0 or 1 allowed */))
		return false;

	if (cmdID == CMD_TRAJECTORY && (npOrder || ud->highTrajectoryType < 2))
		return false;

	if (cmdID == CMD_ONOFF && (npOrder || !ud->onoffable || owner->beingBuilt || ((int)c.GetParam(0) % 2) != (int)c.GetParam(0)/* only 0 or 1 allowed */))
		return false;

	if (cmdID == CMD_CLOAK && (npOrder || !ud->canCloak || ((int)c.GetParam(0) % 2) != (int)c.GetParam(0)/* only 0 or 1 allowed */))
		return false;

	if (cmdID == CMD_STOCKPILE && !stockpileWeapon)
		return false;

	return true;
}


void CCommandAI::GiveCommand(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const KT1::Core::OrderGeom::PlayersOrder::Own own; // KT1 hook UI-156: in the leader's name, but no click of theirs (draw-side only)
	GiveCommand(c, teamHandler.Team(owner->team)->leader, fromSynced, false);
}
// KT1 11-024 (parity, faf-re CUnitCommandQueue): while the unit patrols, a queued patrol point goes in front of the
// oldest entry, so it is the loop's last point, not after the rotated points. false: append as usual.
bool CCommandAI::KT1PatrolInsert(const Command& c)
{
	if (commandQue.empty())
		return false;
	using KT1::Core::Orders::PatrolPrefix;
	PatrolPrefix prefix = PatrolPrefix::Searching;
	std::vector<uint32_t> tags;
	tags.reserve(commandQue.size());
	for (const Command& q: commandQue) {
		const bool point = q.GetID() == CMD_PATROL;
		prefix = KT1::Core::Orders::ScanPatrol(prefix, point, q.GetID() == CMD_FIGHT, q.IsInternalOrder());
		if (prefix == PatrolPrefix::Other) return false;
		tags.push_back(point ? q.GetTag() : 0);
	}
	const int32_t at = KT1::Core::Orders::PatrolInsertIndex(tags, prefix == PatrolPrefix::Active);
	if (at < 0)
		return false;
	commandQue.insert(commandQue.begin() + at, c);
	return true;
}

// KT1 UI-153 v11 R25: whether the order being given came from Lua (a synced gadget, a scene script, or the game's own
// engine rules through Doors::Order), kept from GiveCommand to GiveAllowedCommand (the sub-classes call it with fromSynced
// always true, and a player's order arrives from the net as synced too). The same on every client: set in synced code only.
static bool kt1OrderFromLua = false;
// KT1 ORD-004 v14 R16: a factory's player-set rally queue given on to a new unit (RallyExit) counts as the player's, so
// a queued patrol in it anchors like a direct order. Set only around that call, in synced code.
static bool kt1RallyForPlayer = false;
void CCommandAI::KT1GiveRallyOrder(const Command& c) {
	const bool outer = kt1RallyForPlayer;
	kt1RallyForPlayer = true;
	GiveCommand(c, -1, true, true);
	kt1RallyForPlayer = outer;
}

void CCommandAI::GiveCommand(const Command& c, int playerNum, bool fromSynced, bool fromLua)
{
	RECOIL_DETAILED_TRACY_ZONE;
	{
		const KT1::StepCosts::Slice ask(KT1::StepCosts::GVAsk);
		const KT1::Core::OrderGeom::PlayersOrder answered(playerNum); // KT1 hook UI-156: an order given in its place stands for the click
		if (!eventHandler.AllowCommand(owner, c, playerNum, fromSynced, fromLua))
			return;
	}

	{
		const KT1::StepCosts::Slice tell(KT1::StepCosts::GVTell);
		eventHandler.UnitCommand(owner, c, playerNum, fromSynced, fromLua);
	}
	const bool outer = kt1OrderFromLua;
	kt1OrderFromLua = fromLua;
	if (owner->unitDef->canfly && c.GetID() == CMD_ATTACK && c.GetNumParams() == 1 && int(c.GetParam(0)) == kt1PickedTarget) kt1PickedTarget = -1; // KT1 hook IN2
	{
		const KT1::StepCosts::Slice queue(KT1::StepCosts::GVQueue);
		GiveCommandReal(c, fromSynced); // send to the sub-classes
	}
	if (owner->isSelected) KT1::Core::HudUnitPanel::OrderGiven(); // KT1 item 7 (L20230): draw-side only, the local selection
	kt1OrderFromLua = outer;
}


void CCommandAI::GiveCommandReal(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!AllowedCommand(c, fromSynced))
		return;

	GiveAllowedCommand(c, fromSynced);
}


inline void CCommandAI::SetCommandDescParam0(const Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (unsigned int n = 0; n < possibleCommands.size(); n++) {
		if (possibleCommands[n]->id != c.GetID())
			continue;

		UpdateCommandDescription(n, c);
		break;
	}
}


bool CCommandAI::ExecuteStateCommand(const Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (c.GetID()) {
		case CMD_FIRE_STATE: {
			owner->fireState = (int)c.GetParam(0);

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_MOVE_STATE: {
			owner->moveState = (int)c.GetParam(0);

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_REPEAT: {
			if (c.GetParam(0) == 1) {
				repeatOrders = true;
			} else if (c.GetParam(0) == 0) {
				repeatOrders = false;
			} else {
				// cause some code parts need it to be either 0 or 1,
				// we can not accept any other values as valid
				return false;
			}
			owner->modParams[KT1::Core::HudBuild::REPEAT_GIVEN].value.emplace<float>(1.0f); // KT1 hook: saved with the unit, seen by its own side

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_TRAJECTORY: {
			owner->useHighTrajectory = !!c.GetParam(0);

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_ONOFF: {
			if (c.GetParam(0) == 1) {
				owner->Activate();
			} else if (c.GetParam(0) == 0) {
				owner->Deactivate();
			} else {
				// cause some code parts need it to be either 0 or 1,
				// we can not accept any other values as valid
				return false;
			}

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_CLOAK: {
			if (c.GetParam(0) == 1) {
				owner->wantCloak = true;
			} else if(c.GetParam(0) == 0) {
				owner->wantCloak = false;
			} else {
				// cause some code parts need it to be either 0 or 1,
				// we can not accept any other values as valid
				return false;
			}

			SetCommandDescParam0(c);
			selectedUnitsHandler.PossibleCommandChange(owner);
			return true;
		}
		case CMD_STOCKPILE: {
			int change = 1;
			if (c.GetOpts() & RIGHT_MOUSE_KEY) { change *= -1; }
			if (c.GetOpts() & SHIFT_KEY)       { change *=  5; }
			if (c.GetOpts() & CONTROL_KEY)     { change *= 20; }

			stockpileWeapon->numStockpileQued += change;
			stockpileWeapon->numStockpileQued = std::max(stockpileWeapon->numStockpileQued, 0);

			UpdateStockpileIcon();
			return true;
		}
	}

	// if this is a custom lua command, call CommandFallback
	// (ignoring the result) since it can't stay in the queue
	if (nonQueingCommands.find(c.GetID()) != nonQueingCommands.end()) {
		eventHandler.CommandFallback(owner, c);
		return true;
	}

	return false;
}


void CCommandAI::ClearTargetLock(const Command &c) {
	RECOIL_DETAILED_TRACY_ZONE;
	// if no meta-bit attack lock, clear the order
	if (((c.GetID() == CMD_ATTACK) || (c.GetID() == CMD_MANUALFIRE)) && (c.GetOpts() & META_KEY) == 0)
		owner->DropCurrentAttackTarget();
}


void CCommandAI::GiveAllowedCommand(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (ExecuteStateCommand(c))
		return;

	switch (c.GetID()) {
		case CMD_SELFD: {
			if (owner->unitDef->canSelfD) {
				if (!(c.GetOpts() & SHIFT_KEY) || commandQue.empty()) {
					if (owner->selfDTargetFrame > 0)
						owner->CancelSelfD();
					else
						owner->StartSelfD(owner->unitDef->selfDCountdown);
				}
				else if (commandQue.back().GetID() == CMD_SELFD) {
					commandQue.pop_back();
				} else {
					commandQue.push_back(c);
				}
			}
			return;
		}
		case CMD_WAIT: {
			GiveWaitCommand(c);
			return;
		}
		case CMD_INSERT: {
			ExecuteInsert(c, fromSynced);
			return;
		}
		case CMD_REMOVE: {
			ExecuteRemove(c);
			return;
		}
	}

	// KT1 hook: DS-000148 a full queue takes no more queued orders
	if (!KT1::Core::Orders::QueueTakesOrder((c.GetOpts() & SHIFT_KEY) != 0, commandQue.size()))
		return;

	// flush the queue for immediate commands
	// NOTE: CMD_STOP can be a queued order (!)
	bool kt1KeepWait = false;
	if (!(c.GetOpts() & SHIFT_KEY)) {
		// KT1 10-057: only an accepted replacement should break a builder's
		// current work. Rejected placements, state changes and tail edits keep it.
		kt1KeepWait = KT1::Core::Orders::KeepsPauseOnFlush(dynamic_cast<CBuilderCAI*>(this) != nullptr,
			!commandQue.empty() && commandQue.front().GetID() == CMD_WAIT, c.GetID(), CMD_WAIT, CMD_STOP);   // DS-000086
		if (auto* builder = dynamic_cast<CBuilderCAI*>(this))
			builder->InterruptWork();
		KT1::Orders::QueueReplaced(owner->id);
		KT1::FormationMoves::QueueReplaced(owner->id); // KT1 hook: kt1orderspread
		waitCommandsAI.ClearUnitQueue(owner, commandQue);
		ClearTargetLock((commandQue.empty())? Command(CMD_STOP): commandQue.front());
		ClearCommandDependencies();
		SetOrderTarget(nullptr);
		targetDied = false;

		// if c is an attack command, the actual order-target
		// gets set via ExecuteAttack (called from SlowUpdate
		// at the end of this function)
		commandQue.clear();
		assert(commandQue.empty());
		if (kt1KeepWait) commandQue.push_back(Command(CMD_WAIT, 0));   // DS-000086: the pause outlives the queue edit

		inCommand = CMD_STOP;
	}

	AddCommandDependency(c);

	// KT1 ORD-004 v11 R16 (owner play-test 2026-12-09): a new patrol starts where the unit stands when the order is
	// given, not at the last queued point (stock): a plain move given between the patrol clicks made its target the start.
	// KT1 UI-153 v11 R25 (parity, coordinator 2026-12-09): only a player-given patrol adds that start; a patrol given by
	// Lua (a scene script, a gadget, Formations through Doors::Order, which adds the same start itself) holds only its own
	// points. Not fromSynced: a player's order is synced too (from the net), and the sub-classes pass true for every order.
	namespace KO = KT1::Core::Orders;
	const KO::OrderOrigin kt1Origin = (!kt1OrderFromLua || kt1RallyForPlayer) ? KO::OrderOrigin::Player : KO::OrderOrigin::Script;
	if (c.GetID() == CMD_PATROL && kt1Origin == KO::OrderOrigin::Player) {
		const bool hasPatrol = KO::QueueEndsInPatrol(!commandQue.empty(), !commandQue.empty() && commandQue.back().GetID() == CMD_PATROL);   // DS-000016
		if (KO::AddsPatrolStart(kt1Origin, hasPatrol))
			commandQue.push_back(Command(CMD_PATROL, c.GetOpts(), KT1PatrolAnchor(true)));   // the queue was cleared without shift
	}

	// cancel duplicated commands
	// KT1 hook: SPC-015 mobile products share a launch point. Each queued build makes another unit.
	const bool queueProduct = c.GetID() < 0 && KT1::ExpApi::QueueProduct(owner->unitDef->id, c);
	bool first;
	if (!queueProduct && CancelCommands(c, commandQue, first) > 0) {
		if (first) {
			commandQue.push_front(Command(CMD_STOP));
			SlowUpdate();
		}
		return;
	}

	// do not allow overlapping commands
	if (!queueProduct && !GetOverlapQueued(c).empty())
		return;

	if (c.GetID() == CMD_ATTACK) {
		// avoid weaponless units moving to 0 distance when given attack order
		if (owner->weapons.empty() && (!owner->unitDef->canKamikaze)) {
			commandQue.push_back(Command(CMD_STOP));
			return;
		}
	}

	if (c.GetID() == CMD_PATROL && KT1PatrolInsert(c)) return; // KT1 hook: 11-024 a queued patrol point joins the loop's end
	commandQue.push_back(c);

	// DS-000202: behind a kept pause the new order starts its movement at once
	if (commandQue.size() == (kt1KeepWait ? 2u : 1u) && !owner->beingBuilt && !owner->KT1OrdersHeld()) {   // KT1 parity (RR-6), here and below
		SlowUpdate();
	}
}


void CCommandAI::GiveWaitCommand(const Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (commandQue.empty()) {
		commandQue.push_back(c);
		return;
	}
	else if (c.GetOpts() & SHIFT_KEY) {
		if (commandQue.back().GetID() == CMD_WAIT) {
			waitCommandsAI.RemoveWaitCommand(owner, commandQue.back());
			commandQue.pop_back();
		} else {
			commandQue.push_back(c);
			return;
		}
	}
	else if (commandQue.front().GetID() == CMD_WAIT) {
		waitCommandsAI.RemoveWaitCommand(owner, commandQue.front());
		commandQue.pop_front();
		return;
	}
	else {
		// shutdown the current order
		owner->DropCurrentAttackTarget();

		inCommand = CMD_STOP;
		targetDied = false;

		// KT1 hook: DS-000202 a builder's pause holds its work, not its movement
		const auto* builder = dynamic_cast<const CBuilderCAI*>(this);
		const bool goesOn = builder != nullptr && c.GetNumParams() == 0 && builder->KT1RunsWhilePaused(commandQue.front());
		commandQue.push_front(c);
		if (!goesOn) StopMove(); // see the wait at the head, so the old route cannot coast through it
		return;
	}

	if (commandQue.empty()) {
		if (owner->GetGroup() == nullptr)
			eoh->UnitIdle(*owner);

		eventHandler.UnitIdle(owner);
	} else {
		SlowUpdate();
	}
}


void CCommandAI::ExecuteInsert(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (c.GetNumParams() < 3)
		return;

	// make the command
	Command newCmd((int)c.GetParam(1), (unsigned char)c.GetParam(2));
	for (unsigned int p = 3; p < c.GetNumParams(); p++) {
		newCmd.PushParam(c.GetParam(p));
	}

	// validate the command
	if (!AllowedCommand(newCmd, fromSynced))
		return;

	CCommandQueue* queue = &commandQue;

	bool facBuildQueue = false;
	CFactoryCAI* facCAI = dynamic_cast<CFactoryCAI*>(this);
	if (facCAI != nullptr) {
		if (c.GetOpts() & CONTROL_KEY) {
			// check the build order
			const auto& bOpts = facCAI->buildOptions;
			if ((newCmd.GetID() != CMD_STOP) && (newCmd.GetID() != CMD_WAIT) &&
			    ((newCmd.GetID() >= 0) || (bOpts.find(newCmd.GetID()) == bOpts.end()))) {
				return;
			}
			facBuildQueue = true;
		} else {
			// use the new commands
			queue = &facCAI->newUnitCommands;
		}
	}

	CCommandQueue::iterator insertIt = queue->begin();

	if (c.GetOpts() & ALT_KEY) {
		// treat param0 as a position
		int pos = (int)c.GetParam(0);
		const int qsize = queue->size();

		// convert negative indices, leave positive values untouched
		pos = std::max(0, pos + (qsize + 1) * (pos < 0));
		pos = std::min(pos, qsize);

		std::advance(insertIt, pos);
	} else {
		// treat param0 as a command tag
		const unsigned int tag = (unsigned int)c.GetParam(0);

		bool found = false;

		for (auto ci = queue->begin(); ci != queue->end(); ++ci) {
			const Command& qc = *ci;

			if ((found = (qc.GetTag() == tag))) {
				insertIt = ci;
				break;
			}
		}

		if (!found)
			return;

		if ((c.GetOpts() & RIGHT_MOUSE_KEY) && (insertIt != queue->end())) {
			++insertIt; // insert after the tagged command
		}
	}

	AddCommandDependency(newCmd);

	if (facBuildQueue) {
		facCAI->InsertBuildCommand(insertIt, newCmd);

		if (!owner->KT1OrdersHeld())
			SlowUpdate();

		return;
	}

	// shutdown the current order if the insertion is at the beginning
	if (!queue->empty() && (insertIt == queue->begin())) {
		if (auto* builder = dynamic_cast<CBuilderCAI*>(this))
			builder->InterruptWork();
		inCommand = CMD_STOP;
		targetDied = false;

		SetOrderTarget(nullptr);
		const Command& cmd = queue->front();
		eoh->CommandFinished(*owner, cmd);
		const KT1::Core::Orders::InterruptedOrder interrupted(cmd);
		eventHandler.UnitCmdDone(owner, cmd);
		ClearTargetLock(cmd);
	}

	bool waitNow = queue == &commandQue && insertIt == queue->begin() && newCmd.GetID() == CMD_WAIT;
	if (waitNow && !queue->empty() && newCmd.GetNumParams() == 0) {   // KT1 hook: DS-000202 a builder's pause keeps its movement
		const auto* builder = dynamic_cast<const CBuilderCAI*>(this);
		if (builder != nullptr && builder->KT1RunsWhilePaused(queue->front())) waitNow = false;
	}
	queue->insert(insertIt, newCmd);
	if (waitNow) StopMove(); // 11-073: a wait inserted ahead of a move also parks the navigator

	if (owner->KT1OrdersHeld())
		return;

	SlowUpdate();
}


// KT1 hook DS-000042: internal work is put ahead of the order it is for, and keeps that order's tag
void CCommandQueue::push_front(const Command& cmd)
{
	uint32_t works = 0;
	if (cmd.IsInternalOrder() && cmd.GetID() != CMD_WAIT) {
		works = cmd.GetKT1Works();
		if (works == 0 && !queue.empty())
			works = KT1::Core::Orders::WorksFor(KT1WorkOrder<const Command>{queue.front()});
	}
	queue.push_front(cmd);
	queue.front().SetKT1Works(works);
	queue.front().SetTag(GetNextTag());
	queue.front().KT1StampIssue();
}


void CCommandAI::ExecuteRemove(const Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	CCommandQueue* queue = &commandQue;
	CFactoryCAI* facCAI = dynamic_cast<CFactoryCAI*>(this);

	// if false, remove commands by tag
	const bool removeByID = (c.GetOpts() & ALT_KEY);
	// KT1 11-026: finish a removed head only after every selected tail
	// entry is gone. Factories maintain their own build counts below.
	if (facCAI == nullptr) {
		if (c.GetNumParams() == 0) return;
		const auto selected = [&](const Command& order) {
			const int value = removeByID ? order.GetID() : static_cast<int>(order.GetTag());
			for (unsigned int p = 0; p < c.GetNumParams(); ++p)
				if (value == static_cast<int>(c.GetParam(p))) return true;
			return false;
		};
		// DS-000042: removing a Guard, Patrol or Fight also removes its internal work, by the link each keeps (Core/Orders/WorkLink.h).
		// META: the point was dragged, its new place stands just before it (KT1InputQueue Replace)
		const auto selectedWork = [&](const auto& o) { return selected(o.c); };
		KT1WorkQueue<CCommandQueue, Command> work{commandQue};
		const bool driveMoved = (c.GetOpts() & META_KEY) != 0 && !removeByID && KT1::Core::Orders::MovePatrolWork(work, selectedWork);
		std::vector<unsigned int> ownedTags = KT1::Core::Orders::LinkedWork(work, selectedWork);
		// work without a link (another rule's insert): by its place
		const std::size_t owned = KT1::Core::Orders::LeadIsLinked(work) ? 0 : KT1::Core::Orders::OwnedLeadOnRemoval(commandQue, selected,
			[](const Command& order) { return (order.GetOpts() & INTERNAL_ORDER) != 0; },
			[](const Command& order) {
				const int id = order.GetID();
				return id == CMD_GUARD || id == CMD_PATROL || id == CMD_FIGHT || id == KT1::Core::Orders::CUSTOM_GUARD_GROUND;
			});
		for (std::size_t i = 0; i < owned; ++i) ownedTags.push_back(commandQue[i].GetTag());
		const auto selectedOrOwned = [&](const Command& order) {
			return selected(order) || std::find(ownedTags.begin(), ownedTags.end(), order.GetTag()) != ownedTags.end();
		};
		// DS-000202: a paused builder moves for the order behind its pause; removing that order ends the movement
		const bool pausedMove = commandQue.size() > 1 && commandQue.front().GetID() == CMD_WAIT && commandQue.front().GetNumParams() == 0
			&& selectedOrOwned(commandQue[1]) && dynamic_cast<CBuilderCAI*>(this) != nullptr;
		if (pausedMove) {
			StopMove();
			static_cast<CBuilderCAI*>(this)->InterruptWork(); // DS-000042: nor does its work go on when the pause ends
		}
		kt1RemovingFront = KT1::Core::Orders::RemoveQueued(commandQue, selectedOrOwned, [this](const Command& order) {
			if (order.GetID() == CMD_WAIT) waitCommandsAI.RemoveWaitCommand(owner, order);
		});
		if (kt1RemovingFront) {
			if (KT1::Core::Orders::StopOnRemoval(commandQue, [](const Command& order) { return order.GetID() == CMD_WAIT; }))
				StopMove();
			FinishCommand();
		} else if (driveMoved) {
			inCommand = CMD_STOP; // the drive starts anew, to the new place
			if (!owner->KT1OrdersHeld())
				SlowUpdate();
		}
		return;
	}

	const bool prevRepeat = repeatOrders;
	bool facBuildQueue = false;

	if (facCAI) {
		if (c.GetOpts() & CONTROL_KEY) {
			// keep using the build-order queue
			facBuildQueue = true;
		} else {
			// use the command-queue for new units
			queue = &facCAI->newUnitCommands;
		}
	}

	if ((c.GetNumParams() <= 0) || (queue->size() <= 0))
		return;

	repeatOrders = false;

	for (unsigned int p = 0; p < c.GetNumParams(); p++) {
		const int removeValue = c.GetParam(p); // tag or id

		if (facBuildQueue && !removeByID && (removeValue == 0)) {
			// don't remove commands with tag 0 from build queues, they
			// are used the same way that CMD_STOP is (to void orders)
			continue;
		}

		CCommandQueue::iterator ci;

		do {
			for (ci = queue->begin(); ci != queue->end(); ++ci) {
				const Command& qc = *ci;

				if (removeByID) {
					if (qc.GetID() != removeValue)
						continue;
				} else {
					if (qc.GetTag() != removeValue)
						continue;
				}

				if (qc.GetID() == CMD_WAIT) {
					waitCommandsAI.RemoveWaitCommand(owner, qc);
				}

				if (facBuildQueue) {
					// if ci == queue->begin() and !queue->empty(), this pop_front()'s
					// via CFAI::ExecuteStop; otherwise only modifies *ci (not <queue>)
					if (facCAI->RemoveBuildCommand(ci)) {
						ci = queue->begin();
						break;
					}
				}

				queue->erase(ci);
				ci = queue->begin();

				// the removal may have corrupted the iterator
				break;
			}
		} while (ci != queue->end());
	}

	repeatOrders = prevRepeat;
}


bool CCommandAI::WillCancelQueued(const Command& c) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return (GetCancelQueued(c, commandQue) != commandQue.end());
}

static bool CommandsCancel(const Command& c, const Command& queuedCommand)
{
	const int cmdID = c.GetID();
	const int queuedCmdID = queuedCommand.GetID();
	const bool attackAndFight = (cmdID == CMD_ATTACK && queuedCmdID == CMD_FIGHT && queuedCommand.GetNumParams() == 1);

	if (queuedCommand.GetNumParams() != c.GetNumParams())
		return false;
	if (cmdID != queuedCmdID && (cmdID >= 0 || queuedCmdID >= 0) && !attackAndFight)
		return false;

	if (c.GetNumParams() == 1)
		return KT1::Core::Orders::SameTargetCancels((c.GetOpts() & SHIFT_KEY) != 0, queuedCommand.GetParam(0) == c.GetParam(0)); // KT1 DS-000135

	if (c.GetNumParams() < 3)
		return false;

	if (cmdID < 0) {
		const BuildInfo proposedBuild(c);
		const BuildInfo queuedBuild(queuedCommand);

		if (proposedBuild.def == nullptr || queuedBuild.def == nullptr)
			return false;

		return (CGameHelper::TestQueuedBuildOverlap(queuedBuild, proposedBuild) == QueuedBuildOverlap::Result::CANCEL);
	}

	// KT1 (DS-000178, FAF parity): a queued order at an earlier order's point is appended, the earlier one stays
	if (KT1::Core::Orders::QueuedOrderJoins((c.GetOpts() & SHIFT_KEY) != 0, false))
		return false;
	if ((c.GetPos(0) - queuedCommand.GetPos(0)).SqLength2D() >= (COMMAND_CANCEL_DIST * COMMAND_CANCEL_DIST))
		return false;
	// KT1 (DS-000005, FAF parity): a patrol click near a queued patrol point (its own start included) keeps both
	if (!KT1::Core::Orders::PatrolNearClickCancels(cmdID == CMD_PATROL, queuedCmdID == CMD_PATROL))
		return false;

	return true;
}

CCommandQueue::const_iterator CCommandAI::GetCancelQueued(const Command& c, const CCommandQueue& q) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	CCommandQueue::const_iterator ci = q.end();

	while (ci != q.begin()) {
		--ci; //iterate from the end and dont check the current order
		if (CommandsCancel(c, *ci))
			return ci;
	}

	return q.end();
}


int CCommandAI::CancelCommands(const Command& c, CCommandQueue& q, bool& first)
{
	RECOIL_DETAILED_TRACY_ZONE;
	first = false;
	int cancelCount = 0;

	while (true) {
		CCommandQueue::const_iterator cci = GetCancelQueued(c, q);
		CCommandQueue::iterator ci = q.begin() + (cci - q.begin());

		if (ci == q.end())
			return cancelCount;

		first = first || (ci == q.begin());
		cancelCount++;

		CCommandQueue::iterator firstErase = ci;
		CCommandQueue::iterator lastErase = ci;

		++ci;

		if ((ci != q.end()) && (ci->GetID() == CMD_WAIT)) {
			waitCommandsAI.RemoveWaitCommand(owner, *ci);
			lastErase = ci;
			cancelCount++;
			++ci;
		}

		++lastErase; // STL: erase the range [first, last)
		q.erase(firstErase, lastErase);

		if (c.GetID() >= 0)
			return cancelCount; // only delete one non-build order
	}

	return cancelCount;
}


std::vector<Command> CCommandAI::GetOverlapQueued(const Command& c) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return GetOverlapQueued(c, commandQue);
}


std::vector<Command> CCommandAI::GetOverlapQueued(const Command& c, const CCommandQueue& q) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1 (DS-000178, FAF parity): a queued order that is not a build overlaps nothing, or it would be dropped
	if (KT1::Core::Orders::QueuedOrderJoins((c.GetOpts() & SHIFT_KEY) != 0, c.GetID() < 0))
		return {};

	CCommandQueue::const_iterator ci = q.end();
	std::vector<Command> v;
	BuildInfo cbi(c);

	if (ci != q.begin()) {
		do {
			--ci; //iterate from the end and dont check the current order
			const Command& t = *ci;

			if (t.GetNumParams() != c.GetNumParams())
				continue;

			if (t.GetID() == c.GetID() || (c.GetID() < 0 && t.GetID() < 0)) {
				if (c.GetNumParams() == 1) {
					// assume the param is a unit or feature id
					if (t.GetParam(0) == c.GetParam(0)) {
						v.push_back(t);
					}
				}
				else if (c.GetNumParams() >= 3) {
					// assume c and t are positional commands
					// NOTE: uses a BuildInfo structure, but <t> can be ANY command
					BuildInfo tbi;
					if (tbi.Parse(t)) {
						if (cbi.def == NULL) continue;
						if (tbi.def == NULL) continue;

						if (CGameHelper::TestQueuedBuildOverlap(tbi, cbi) != QueuedBuildOverlap::Result::NONE) {
							v.push_back(t);
						}
					} else {
						if ((cbi.pos - tbi.pos).SqLength2D() >= (COMMAND_CANCEL_DIST * COMMAND_CANCEL_DIST))
							continue;
						if ((c.GetOpts() & SHIFT_KEY) != 0 && c.IsInternalOrder())
							continue;

						v.push_back(t);
					}
				}
			}
		} while (ci != q.begin());
	}
	return v;
}


bool CCommandAI::KT1TookIt(const Command& c) const
{
	return c.GetNumParams() == 1 && KT1::Core::Orders::TookItself(int(c.GetParam(0)), c.GetTag(), kt1PickedTarget, kt1PickedTag, owner->unitDef->canfly);
}

void CCommandAI::KT1Takes(const Command& attack)
{
	kt1PickedTarget = int(attack.GetParam(0));
	kt1PickedTag = attack.GetTag();
}

// KT1 hook IN2: a player's order on a jammer's false contact, for a fixed unit as for a mobile one
bool CCommandAI::KT1OrdersFalse(const CUnit* target) const
{
	if (target == nullptr || commandQue.empty() || KT1::IntelCoverageApi::BodyOf(target) == target)
		return false;
	const Command& c = commandQue.front();
	return (c.GetID() == CMD_ATTACK || c.GetID() == CMD_MANUALFIRE) && c.GetNumParams() == 1 && int(c.GetParam(0)) == target->id
		&& !c.IsInternalOrder() && !KT1TookIt(c) && KT1::IntelCoverageApi::OrderHolds(target);
}

int CCommandAI::UpdateTargetLostTimer(int targetUnitID)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const CUnit* targetUnit = unitHandler.GetUnit(targetUnitID);
	const UnitDef* targetUnitDef = (targetUnit != nullptr)? targetUnit->unitDef: nullptr;

	if (targetUnit == nullptr)
		return (targetLostTimer = 0);

	// KT1 hook: IN2, a false contact is of an immobile type, but is there only while its jammer is found, and gone at once without
	if (KT1::IntelCoverageApi::BodyOf(targetUnit) != targetUnit) {
		if (KT1FollowsLost(targetUnit) || KT1::IntelCoverageApi::HoldsFalse(owner->allyteam, targetUnit, !owner->unitDef->IsImmobileUnit()))
			return (targetLostTimer = TARGET_LOST_TIMER);
		return (targetLostTimer = 0);
	}
	if (targetUnitDef->IsImmobileUnit())
		return (targetLostTimer = TARGET_LOST_TIMER);

	// keep tracking so long as target is on radar (or indefinitely if immobile)
	if ((targetUnit->losStatus[owner->allyteam] & LOS_INRADAR))
		return (targetLostTimer = TARGET_LOST_TIMER);

	return (std::max(--targetLostTimer, 0));
}


static const KT1::Core::IntelMemory::Record* KT1RecordOf(const CUnit* owner, int unit)
{
	const auto* records = KT1::IntelMemoryApi::Records(owner->allyteam);
	if (records == nullptr)
		return nullptr;
	const auto it = records->find(unit);
	return (it != records->end()) ? &it->second : nullptr;
}

void CCommandAI::KT1RemoveFront()
{
	owner->DropCurrentAttackTarget();
	ExecuteRemove(Command(CMD_REMOVE, 0, commandQue.front().GetTag()));
}

// what the unit being deleted was: DependentDied has only its id (CSolidObject::GetDeletingRefID)
static int kt1GoneDef = -1;
static float3 kt1GonePos;
void CCommandAI::KT1SetGone(const CUnit* unit)
{
	kt1GoneDef = unit->unitDef->id;
	kt1GonePos = unit->pos;
}

bool CCommandAI::KT1OntoGhost(int target, int def, const float3& pos)
{
	const auto* r = KT1RecordOf(owner, target);
	if (!KT1::Core::Orders::GhostStands(r, def, pos.x, pos.z))
		return false;
	bool front = false;
	for (auto it = commandQue.begin(); it != commandQue.end(); ++it) {
		Command& c = *it;
		if (c.GetID() != CMD_ATTACK || c.GetNumParams() != 1 || int(c.GetParam(0)) != target || c.IsInternalOrder())
			continue;
		if (KT1TookIt(c))   // the unit took it by itself: its own order goes on
			continue;
		c.SetParam(0, r->x);   // in place: its tag, options and place in the queue stay
		c.PushParam(CGround::GetHeightAboveWater(r->x, r->z));
		c.PushParam(r->z);
		c.SetKT1After(KT1::Core::Orders::OnGhost(target));
		front |= (it == commandQue.begin());
	}
	if (front) {   // begins again, as an attack on that place
		inCommand = CMD_STOP;
		SetOrderTarget(nullptr);
		targetDied = false;
	}
	return front;
}

bool CCommandAI::KT1EndsAtKill()
{
	const Command& c = commandQue.front();
	if (c.GetID() != CMD_ATTACK || c.GetNumParams() != 1 || c.IsInternalOrder())
		return false;
	const CUnit* target = unitHandler.GetUnit(c.GetParam(0));
	if (target == nullptr || !target->isDead)
		return false;
	if (KT1OntoGhost(target->id, target->unitDef->id, target->pos)) {
		owner->DropCurrentAttackTarget();
		return true;
	}
	KT1DriveOn();
	KT1RemoveFront();
	return true;
}

bool CCommandAI::KT1GhostOver()
{
	const Command& c = commandQue.front();
	const int ghost = KT1::Core::Orders::GhostOf(c.GetKT1After());
	if (ghost < 0 || KT1::Core::Orders::GhostStands(KT1RecordOf(owner, ghost), c.GetParam(0), c.GetParam(2)))
		return false;
	KT1DriveOn();
	KT1RemoveFront();
	return true;
}

void CCommandAI::ExecuteAttack(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(owner->unitDef->canAttack);

	// KT1 hook: port 17-074, a coordinated attack holds its fire and its place until the linked attacks are reached
	if (c.GetID() == CMD_ATTACK && inCommand != CMD_ATTACK && !c.IsInternalOrder() && KT1::Orders::AttackWaits(owner->id, c.GetTag()))
		return;
	if (KT1GhostOver() || KT1EndsAtKill())   // KT1 hook: IN2
		return;

	if (inCommand == CMD_ATTACK) {
		if (targetDied || (c.GetNumParams() == 1 && UpdateTargetLostTimer(int(c.GetParam(0))) == 0)) {
			FinishCommand();
			return;
		}
		if (SkipCrashingTarget(orderTarget)) {
			owner->DropCurrentAttackTarget();
			FinishCommand();
			return;
		}
		if (!(c.GetOpts() & ALT_KEY) && SkipParalyzeTarget(orderTarget)) {
			FinishCommand();
			return;
		}
	} else {
		if (c.GetNumParams() == 1) {
			CUnit* targetUnit = unitHandler.GetUnit(c.GetParam(0));

			if (targetUnit == nullptr) {
				FinishCommand();
				return;
			}
			if (targetUnit == owner) {
				FinishCommand();
				return;
			}
			if (targetUnit->GetTransporter() != nullptr && !modInfo.targetableTransportedUnits) {
				FinishCommand();
				return;
			}
			if (SkipCrashingTarget(targetUnit)) {
				FinishCommand();
				return;
			}

			SetOrderTarget(targetUnit);
			owner->AttackUnit(targetUnit, !c.IsInternalOrder(), c.GetID() == CMD_MANUALFIRE);
			inCommand = CMD_ATTACK;
		} else {
			owner->AttackGround(c.GetPos(0), !c.IsInternalOrder(), c.GetID() == CMD_MANUALFIRE);
			inCommand = CMD_ATTACK;
		}
	}
}


void CCommandAI::ExecuteStop(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	owner->DropCurrentAttackTarget();

	for (CWeapon* w: owner->weapons) {
		w->DropCurrentTarget();
	}

	FinishCommand();
}


void CCommandAI::SlowUpdate()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (gs->paused) // Commands issued may invoke SlowUpdate when paused
		return;
	if (commandQue.empty()) {
		return;
	}

	Command& c = commandQue.front();

	switch (c.GetID()) {
		case CMD_WAIT: {
			return;
		}
		case CMD_SELFD: {
			if (owner->selfDTargetFrame > 0)
				owner->CancelSelfD();
			else if (owner->unitDef->canSelfD)
				owner->StartSelfD(owner->unitDef->selfDCountdown);
			FinishCommand();
			return;
		}
		case CMD_STOP: {
			ExecuteStop(c);
			return;
		}
		case CMD_ATTACK: {
			ExecuteAttack(c);
			return;
		}
		case CMD_MANUALFIRE: {
			ExecuteAttack(c);
			return;
		}
	}

	if (ExecuteStateCommand(c)) {
		FinishCommand();
		return;
	}

	// luaRules wants the command to stay at the front
	if (!eventHandler.CommandFallback(owner, c))
		return;

	// KT1: a fallback may kill its unit (SPC-007 sacrifice); the forced kill clears the queue, so nothing is left to finish
	if (commandQue.empty())
		return;

	FinishCommand();
}


int CCommandAI::GetDefaultCmd(const CUnit* pointed, const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (pointed != nullptr) {
		if (!teamHandler.Ally(gu->myAllyTeam, pointed->allyteam)) {
			if (IsAttackCapable())
				return CMD_ATTACK;
		}
	}

	return CMD_STOP;
}


void CCommandAI::AddDeathDependence(CObject* o, DependenceType dep) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (dep == DEPENDENCE_COMMANDQUE) {
		if (commandDeathDependences.insert(o).second) // prevent multiple dependencies for the same object
			CObject::AddDeathDependence(o, dep);
		return;
	}
	CObject::AddDeathDependence(o, dep);
}


void CCommandAI::DeleteDeathDependence(CObject* o, DependenceType dep) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (dep == DEPENDENCE_COMMANDQUE) {
		if (commandDeathDependences.erase(o))
			CObject::DeleteDeathDependence(o, dep);
		return;
	}
	CObject::DeleteDeathDependence(o,dep);
}


void CCommandAI::DependentDied(CObject* o)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (o == orderTarget) {
		targetDied = true;
		orderTarget = nullptr;
	}

	if (commandDeathDependences.erase(o) && o != owner) {
		CFactoryCAI* facCAI = dynamic_cast<CFactoryCAI*>(this);
		// KT1 hook: IN2, before the orders on it are removed
		if (const int gone = CSolidObject::GetDeletingRefID(); facCAI == nullptr && !commandQue.empty() && !KT1OntoGhost(gone, kt1GoneDef, kt1GonePos)) {
			const Command& front = commandQue.front();
			if (front.GetID() == CMD_ATTACK && front.GetNumParams() == 1 && int(front.GetParam(0)) == gone) KT1DriveOn();
		}
		CCommandQueue& dq = facCAI ? facCAI->newUnitCommands : commandQue;
		int lastTag;
		int curTag = -1;
		do {
			lastTag = curTag;
			for (CCommandQueue::iterator qit = dq.begin(); qit != dq.end(); ++qit) {
				Command &c = *qit;
				int cpos;
				if (c.IsObjectCommand(cpos) && (c.GetParam(cpos) == CSolidObject::GetDeletingRefID())) {
					ExecuteRemove(Command(CMD_REMOVE, 0, curTag = c.GetTag()));
					break;
				}
			}
		} while(curTag != lastTag);
	}
}



void CCommandAI::FinishCommand()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1 hook: something reached from inside an order's own step may have removed that order (L21777: a load's attach);
	// there is then nothing left to finish
	if (commandQue.empty())
		return;

	const Command cmd = commandQue.front(); // copy is needed here

	const bool dontRepeat = (cmd.IsInternalOrder());
	const bool pushCommand = (cmd.GetID() != CMD_STOP && cmd.GetID() != CMD_PATROL);

	const bool cancelled = kt1RemovingFront;
	// KT1 hook: OR4a, its tries begin anew when its turn comes round
	const bool rotates = KT1::Core::Orders::GroundAttackRotates(std::exchange(kt1GroundDone, false) && !cancelled, dontRepeat, commandQue.size());
	if (KT1::Core::Orders::RequeueFinished(repeatOrders, !dontRepeat && pushCommand, kt1RemovingFront) || rotates)
		commandQue.push_back(cmd);
	if (rotates) {
		kt1GroundShots = 0;
		for (CWeapon* w: owner->weapons)
			w->kt1GroundShots = 0;
	}

	commandQue.pop_front();

	inCommand = CMD_STOP;
	targetDied = false;

	SetOrderTarget(nullptr);
	eoh->CommandFinished(*owner, cmd);
	if (cancelled) {
		const KT1::Core::Orders::InterruptedOrder interrupted(cmd);
		eventHandler.UnitCmdDone(owner, cmd);
	} else {
		eventHandler.UnitCmdDone(owner, cmd);
	}
	ClearTargetLock(cmd);

	if (commandQue.empty()) {
		if (owner->GetGroup() == nullptr)
			eoh->UnitIdle(*owner);

		eventHandler.UnitIdle(owner);
	}

	// avoid infinite loops: allow as many re-entries per frame as there were
	// orders queued when the first one finished, so a run of orders that end
	// as soon as they start (dead or crashing targets) is worked through in
	// one update, while repeat orders re-pushing themselves still terminate.
	// Also cap recursion: a large queue must not exhaust the native stack.
	if (lastFinishCommand != gs->frameNum) {
		lastFinishCommand = gs->frameNum;
		constexpr size_t MAX_FINISH_COMMAND_REENTRIES = 64;
		finishCommandBudget = static_cast<int>(std::min(commandQue.size(), MAX_FINISH_COMMAND_REENTRIES));
	} else if (finishCommandBudget <= 0) {
		return;
	} else {
		finishCommandBudget--;
	}

	if (owner->KT1OrdersHeld())
		return;

	SlowUpdate();
}

void CCommandAI::AddStockpileWeapon(CWeapon* weapon)
{
	RECOIL_DETAILED_TRACY_ZONE;
	stockpileWeapon = weapon;

	SCommandDescription c;

	c.id   = CMD_STOCKPILE;
	c.type = CMDTYPE_ICON;

	c.action   = "stockpile";
	c.name     = "0/0";
	c.tooltip  = c.action + ": Queue up ammunition for later use";
	c.iconname = "bitmaps/armsilo1.bmp";

	possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
}

void CCommandAI::StockpileChanged(CWeapon* weapon)
{
	RECOIL_DETAILED_TRACY_ZONE;
	UpdateStockpileIcon();
}

void CCommandAI::UpdateStockpileIcon()
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (unsigned int n = 0; n < possibleCommands.size(); n++) {
		if (possibleCommands[n]->id != CMD_STOCKPILE)
			continue;
		SCommandDescription c = *possibleCommands[n];
		c.name =
			IntToString(stockpileWeapon->numStockpiled                                    ) + "/" +
			IntToString(stockpileWeapon->numStockpiled + stockpileWeapon->numStockpileQued);
		UpdateCommandDescription(n, std::move(c));

		selectedUnitsHandler.PossibleCommandChange(owner);
		break;
	}
}

void CCommandAI::WeaponFired(CWeapon* weapon, const bool searchForNewTarget, bool raiseEvent)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (inCommand != CMD_ATTACK || commandQue.empty())
		return;

	const Command& c = commandQue.front();

	const bool haveGroundAttackCmd = (c.GetID() == CMD_ATTACK && c.GetNumParams() >= 3);
	const bool haveAreaAttackCmd = (c.GetID() == CMD_AREA_ATTACK);

	bool orderFinished = false;

	if (searchForNewTarget) {
		// manual fire or attack commands with meta will only fire a single salvo
		// noAutoTarget weapons finish an attack commands after a
		// salvo if they have more orders queued
		if (weapon->weaponDef->manualfire && !(c.GetOpts() & META_KEY))
			orderFinished = true;

		if (weapon->noAutoTarget && !(c.GetOpts() & META_KEY) && haveGroundAttackCmd && HasMoreMoveCommands())
			orderFinished = kt1GroundDone = true;

		// if we have an area-attack command and this was the
		// last salvo of our main weapon, assume we completed an attack
		// (run) on one position and move to the next
		//
		// if we have >= 2 consecutive CMD_ATTACK's, then
		//   SelectNAATP --> FinishCommand (inCommand=false) -->
		//   SlowUpdate --> ExecuteAttack (inCommand=true) -->
		//   queue has advanced
		//
		// @SelectNewAreaAttackTargetOrPos
		// return argument says if a new area attack target was chosen, else finish current command
		if (haveAreaAttackCmd) {
			orderFinished = !SelectNewAreaAttackTargetOrPos(c);
		}

		// DS-000032 (parity: FAF AttackGroundTries / AAS_OverShotCount): after its tries at a ground
		// point, a ground attack with another order behind it completes and the queue moves on
		if (haveGroundAttackCmd && weapon == KT1GroundWeapon(c.GetPos(0))) {
			namespace KO = KT1::Core::Orders;
			kt1GroundShots = KO::GroundShots(kt1GroundShots, kt1GroundShotsTag, c.GetTag()) + 1;
			kt1GroundShotsTag = c.GetTag();
			if (KO::GroundAttackDone(kt1GroundShots, commandQue.size() > 1))
				orderFinished = kt1GroundDone = true;
		}
	}

	// if this fails, we need to take a copy at top instead of a reference
	assert(&c == &commandQue.front());

	if (raiseEvent)
		eoh->WeaponFired(*owner, *(weapon->weaponDef));

	if (!orderFinished)
		return;

	FinishCommand();
}

// OR4a: only the weapon chosen for the point counts tries: the first, in the unit's order, that may shoot at it
// (PARITY:CAcquireTargetTask.cpp:405-475)
const CWeapon* CCommandAI::KT1GroundWeapon(const float3& point) const
{
	const SWeaponTarget target(point, true);
	for (const CWeapon* w: owner->weapons) {
		if (!w->weaponDef->manualfire && w->Kt1ModeOn() && w->TestTarget(point, target))
			return w;
	}
	return nullptr;
}

void CCommandAI::PushOrUpdateReturnFight(const float3& cmdPos1, const float3& cmdPos2)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(!commandQue.empty());
	Command& c = commandQue.front();
	assert(c.GetID() == CMD_FIGHT && c.GetNumParams() >= 3);

	const float3 pos = ClosestPointOnLine(cmdPos1, cmdPos2, owner->pos);
	if (c.GetNumParams() >= 6) {
		c.SetPos(0, pos);
	} else {
		// make the new fight command inherit <c>'s options
		Command c2(CMD_FIGHT, c.GetOpts(), pos);
		c2.PushPos(c.GetPos(0));
		commandQue.push_front(c2);
	}
}


bool CCommandAI::HasCommand(int cmdID) const {
	RECOIL_DETAILED_TRACY_ZONE;
	if (commandQue.empty())
		return false;
	if (cmdID < 0)
		return ((commandQue.front()).IsBuildCommand());

	return ((commandQue.front()).GetID() == cmdID);
}

bool CCommandAI::HasMoreMoveCommands(bool skipFirstCmd) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto pred = [](const Command& c) { return (c.IsMoveCommand()); };
	const auto iter = std::find_if(commandQue.begin() + int(skipFirstCmd && !commandQue.empty()), commandQue.end(), pred);

	return (iter != commandQue.end());
}


bool CCommandAI::CanChangeFireState() const {
	const auto& def = *owner->unitDef;
	return def.CanChangeFireState() || KT1::Core::Orders::ManualFireControl(def.canFireControl, def.customParams);
}
bool CCommandAI::SkipCrashingTarget(const CUnit* target) const
{
	return (target != nullptr && !modInfo.fireAtCrashing && target->IsCrashing());
}

bool CCommandAI::SkipParalyzeTarget(const CUnit* target) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	if ((target == nullptr) || (owner->weapons.empty()))
		return false;

	const CWeapon* w = owner->weapons.front();

	if (!w->weaponDef->paralyzer)
		return false;

	// skip units that are visible and already stunned
	return ((target->losStatus[owner->allyteam] & LOS_INLOS) && target->IsStunned() && HasMoreMoveCommands());
}


void CCommandAI::StopAttackingTargetIf(const std::function<bool(const CUnit*)>& pred)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const auto hasTarget = [&](const Command& c) { return (c.GetNumParams() == 1 && (c.GetID() == CMD_FIGHT || c.GetID() == CMD_ATTACK)); };
	const auto removeCmd = [&](const Command& c) { return (hasTarget(c) && pred(unitHandler.GetUnit(c.GetParam(0)))); };

	const bool frontRemoved = (!commandQue.empty() && removeCmd(commandQue.front()));

	commandQue.erase(std::remove_if(commandQue.begin(), commandQue.end(), removeCmd), commandQue.end());

	// the order being executed was erased without FinishCommand; clear its
	// execution state so the next queued order starts fresh instead of being
	// judged against the old target (or never initialised at all)
	if (frontRemoved) {
		inCommand = CMD_STOP;
		targetDied = false;
		SetOrderTarget(nullptr);
	}
}

void CCommandAI::StopAttackingAllyTeam(int ally)
{
	RECOIL_DETAILED_TRACY_ZONE;
	StopAttackingTargetIf([&](const CUnit* t) { return (t != nullptr && t->allyteam == ally); });
}

// KT1 parity (faf-re CWldSession ResolveGroupMoveAnchorOrDetectPatrol, L20179): with shift a new patrol starts at the
// end of the last queued order that has a place (Move A, Shift-Patrol B: the loop runs A, B), not where the unit stands
// when the order is given; without shift, or with nothing placed queued, it starts where the unit stands.
float3 CCommandAI::KT1PatrolAnchor(bool shift) const {
	namespace KO = KT1::Core::Orders;
	if (commandQue.empty()) return owner->pos;
	const Command& last = commandQue.back();
	const bool hasPos = last.GetNumParams() >= 3;
	const float3 p = hasPos ? last.GetPos(0) : owner->pos;
	const KO::StartPoint s = KO::PatrolStartPoint(shift, true, last.GetID() == CMD_PATROL, hasPos, {p.x, p.y, p.z},
	                                              {owner->pos.x, owner->pos.y, owner->pos.z});
	return {s.x, s.y, s.z};
}
