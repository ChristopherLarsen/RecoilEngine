/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <cassert>

#include "BuilderCAI.h"
#include "Game/KT1/Core/Orders/PauseKeep.h" // KT1 hook: DS-000202 what a pause lets go on
#include "Game/KT1/Core/Common/Reach.h"       // KT1 hook: how far a builder works (BLD-005 R5)
#include "Game/KT1/Core/Common/PerStep.h" // KT1 hook: SIM-10HZ, counts and speeds set at 30 steps a second
#include "Game/KT1/Core/UnitScript/Shots.h" // KT1 hook: SIM-10HZ, LiveReload
#include "Game/KT1/Core/Orders/GuardRules.h" // KT1 hook: KT1-NEXT-1317 guard ends aboard a transport
#include "Game/KT1/Core/Input/Cursor.h"    // KT1 hook: right-click capture (DS-000109)
#include "Game/KT1/Rules/Common/Doors.h"      // KT1 hook: patrol work (ORD-004 R3, R5)
#include "Game/KT1/Rules/Orders/OrdersApi.h" // KT1 hook: patrol work (ORD-004 R3, R5)
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: a group sets off row by row (MO2b)
#include "Game/KT1/Rules/Placement/PlacementApi.h"  // KT1 hook: start-time refusal (BLD-004 R3, R4)
#include "Game/KT1/Core/Move/Arrival.h"              // KT1 hook: InGoalCell (BLD-005 R7)
#include "Game/KT1/Core/Placement/PlacementRules.h" // KT1 hook: AtStand (BLD-005 R7)
#include "Game/KT1/Core/Cues/CueState.h"           // KT1 hook: a capture of a dead target ends (DS-000106)
#include "Game/KT1/Core/Exp/ExpState.h"               // KT1 hook: a mobile factory's next product (SPC-015)
#include "Game/KT1/Rules/Exp/ExpApi.h"                // KT1 hook: mobile factories (SPC-015)
#include "Game/KT1/Core/Orders/PatrolWork.h"        // KT1 hook: what counts as standing still (OR9b)
#include "Game/KT1/Rules/Builders/RepairFacts.h"   // KT1 hook: repair hold and airborne refusal (port 10-069)
#include "ExternalAI/EngineOutHandler.h"
#include "Game/GameHelper.h"
#include "Game/SupComBuildSnap.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Map/Ground.h"
#include "Map/MapDamage.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/GroundMoveType.h"   // KT1 hook: KT1FaceBody
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveMath/MoveMath.h"
#include "System/Threading/ThreadPool.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Units/CommandAI/BuilderCaches.h"
#include "System/SpringMath.h"
#include "System/StringUtil.h"
#include "System/EventHandler.h"
#include "System/Exceptions.h"
#include "System/Log/ILog.h"
#include "System/creg/STL_Map.h"
#include "Rendering/Models/3DModel.hpp"

#include "System/Misc/TracyDefs.h"
#include "Sim/Weapons/Weapon.h"


// KT1 hook: ORD-004 R3, R5, a patrol order is in the queue, or the order is an attack-move (ORD-003 v3 R9: only an unarmed
// builder keeps one as a fight order, and it works along it as on a patrol)
static bool KT1OnPatrol(const CCommandQueue& queue) {
	bool first = true;
	for (const Command& c: queue) {
		if (c.GetID() == CMD_PATROL) return true;
		if (first && !c.IsInternalOrder()) {
			if (c.GetID() == CMD_FIGHT) return true;
			first = false;
		}
	}
	return false;
}

// KT1 hook: DS-000245, a patrolling builder that has chosen something to reclaim waits where it is until it starts on it
static bool KT1PatrolHold(CUnit* owner, const CCommandQueue& queue) {
	if (!KT1::Orders::PatrolHolds(KT1::Doors::Now(), owner->id) || !KT1OnPatrol(queue))
		return false;
	owner->moveType->StopMoving();
	if (owner->unitDef->canfly) owner->moveType->goalPos = owner->pos;   // its stop keeps the old goal, which would not be given again
	return true;
}

// KT1 hook (BLD-005 R5/R6; BP1a, BP3a): the original measures planar distance less the larger side of the builder's footprint
// and the larger side of the target's skirt, against the build distance; work under way may go on to twice that
// (faf-re CUnitMobileBuildTask.cpp:475-488, CUnitRepairTask.cpp:317-328, 449, 495, 571); a flying builder as any other. Defs with
// an explicit radius and stationary builders keep the engine's.
static float KT1SiteRadius(const CUnit& builder, const UnitDef& def, int facing, const float3& pos, bool range3D, float radius, bool working = false) {
	if (def.buildeeBuildRadius >= 0.0f || !builder.unitDef->canmove) return radius;
	const auto* b = dynamic_cast<const CBuilder*>(&builder);
	if (b == nullptr) return radius;
	namespace Reach = KT1::Core::Reach;
	float side = def.kt1ReachSide;
	float x1 = 0.0f, z1 = 0.0f, x2 = 0.0f, z2 = 0.0f;
	if (KT1::Placement::SiteSkirt(def.id, pos.x, pos.z, facing, x1, z1, x2, z2)) side = std::max(x2 - x1, z2 - z1);
	return Reach::Radius(b->buildDistance, builder.unitDef->kt1ReachSide, side,
		range3D ? builder.pos.y - pos.y : 0.0f, working);
}

// where a builder's reach to its target is measured: the original takes a guarded factory, not the unit it makes
// (CUnitRepairTask.cpp:420-433)
static const CWorldObject* KT1WorkAt(const CWorldObject* obj, const CCommandQueue& queue) {
	if (queue.size() < 2 || queue[0].GetID() != CMD_REPAIR || queue[1].GetID() != CMD_GUARD) return obj;
	const auto* factory = dynamic_cast<const CFactory*>(unitHandler.GetUnit(queue[1].GetParam(0)));
	return (factory != nullptr && factory->curBuild != nullptr && factory->curBuild == obj) ? factory : obj;
}

// KT1 hook: the same for a reclaim or a capture: the gap between the two footprints, up to limit (CUnitReclaimTask.cpp:502-505, 523, 600,
// CUnitCaptureTask.cpp:128-139). A wreck counts the footprint of its unit, a map prop its own, one cell as a mobile unit's
static float KT1TakeRadius(const CBuilder& builder, const CWorldObject& obj, bool range3D, float limit) {
	if (!builder.unitDef->canmove) return obj.buildeeRadius;
	namespace Reach = KT1::Core::Reach;
	float side = 0.0f;
	if (const auto* unit = dynamic_cast<const CUnit*>(&obj); unit != nullptr) {
		if (unit->unitDef->buildeeBuildRadius >= 0.0f) return obj.buildeeRadius;
		side = unit->unitDef->kt1ReachSide;
	} else if (const auto* feature = dynamic_cast<const CFeature*>(&obj); feature != nullptr) {
		side = (feature->udef != nullptr) ? feature->udef->kt1ReachSide
			: Reach::BodySide(feature->xsize, feature->zsize, std::max(feature->xsize, feature->zsize) <= 2, false, 0, 0);
	} else {
		return obj.buildeeRadius;
	}
	return Reach::RadiusFor(limit, builder.buildDistance, builder.unitDef->kt1ReachSide, side, range3D ? builder.pos.y - obj.pos.y : 0.0f);
}

// walked: it has done its walk to obj, or is reclaiming it
static float KT1ReclaimRadius(const CBuilder& builder, const CWorldObject& obj, const CCommandQueue& queue, bool range3D, bool walked) {
	const bool wreck = walked && dynamic_cast<const CFeature*>(&obj) != nullptr;
	const bool patrol = wreck && !queue.empty() && queue.front().IsInternalOrder() && KT1OnPatrol(queue);   // the patrol's own job
	const float scan = patrol ? KT1::Orders::GuardScanOf(KT1::Doors::Now(), builder.unitDef->id) : 0.0f;
	return KT1TakeRadius(builder, obj, range3D, KT1::Core::Reach::ReclaimLimit(builder.buildDistance, scan, wreck, patrol, walked));
}

// at: KT1WorkAt(obj); leash: work under way counts twice the build distance
static float KT1AssistRadius(const CUnit& builder, const CWorldObject& obj, const CWorldObject& at, const CCommandQueue& queue, bool range3D, bool leash = true) {
	const auto* b = dynamic_cast<const CBuilder*>(&builder);
	const int cmd = queue.empty() ? CMD_STOP : queue.front().GetID();
	if (b != nullptr && (cmd == CMD_RECLAIM || b->curReclaim == &obj)) return KT1ReclaimRadius(*b, obj, queue, range3D, leash && b->curReclaim == &obj);
	if (b != nullptr && (cmd == CMD_CAPTURE || b->curCapture == &obj))
		return KT1TakeRadius(*b, obj, range3D, KT1::Core::Reach::CaptureLimit(leash && b->curCapture == &obj));
	if (queue.empty()) return obj.buildeeRadius;
	if (cmd >= 0 && cmd != CMD_REPAIR && cmd != CMD_GUARD) return obj.buildeeRadius;
	const auto* target = dynamic_cast<const CUnit*>(&at);
	if (target == nullptr) return obj.buildeeRadius;
	return KT1SiteRadius(builder, *target->unitDef, target->buildFacing, target->pos, range3D, at.buildeeRadius,
		leash && b != nullptr && b->curBuild != nullptr && b->curBuild == &obj);
}

CR_BIND_DERIVED(CBuilderCAI ,CMobileCAI , )

CR_REG_METADATA(CBuilderCAI , (
	CR_MEMBER(ownerBuilder),
	CR_MEMBER(building),
	CR_MEMBER(range3D),
	CR_IGNORED(build),
	CR_IGNORED(buildOptions),

	CR_MEMBER(cachedRadiusId),
	CR_MEMBER(cachedRadius),

	CR_MEMBER(buildRetries),
	CR_MEMBER(randomCounter),

	CR_MEMBER(lastPC1),
	CR_MEMBER(lastPC2),
	CR_MEMBER(lastPC3),
	CR_MEMBER(kt1LegGoal),
	CR_MEMBER(kt1LegStart),
	CR_MEMBER(kt1Stand),
	CR_MEMBER(kt1StandState),
	CR_MEMBER(kt1StandFrame),
	CR_MEMBER(kt1StandFrom),
	CR_MEMBER(kt1StandTries),
	CR_MEMBER(kt1StandUnit),
	CR_MEMBER(kt1WorkTag),
	CR_MEMBER(kt1WorkPos),
	CR_IGNORED(kt1PauseLifted),
	CR_IGNORED(kt1Mobile),
	CR_IGNORED(kt1KeepProduct),
	CR_POSTLOAD(PostLoad),
	CR_PREALLOC(GetPreallocContainer)
))

static std::string GetUnitDefBuildOptionToolTip(const UnitDef* ud, bool disabled) {
	RECOIL_DETAILED_TRACY_ZONE;
	std::string tooltip;

	if (disabled) {
		tooltip = "\xff\xff\x22\x22" "DISABLED: " "\xff\xff\xff\xff";
	} else {
		tooltip = "Build: ";
	}

	tooltip += (ud->humanName + " - " + ud->tooltip);
	tooltip += ("\nHealth "      + FloatToString(ud->health,      "%.0f"));
	tooltip += ("\nMetal cost "  + FloatToString(ud->cost.metal,  "%.0f"));
	tooltip += ("\nEnergy cost " + FloatToString(ud->cost.energy, "%.0f"));
	tooltip += ("\nBuild time "  + FloatToString(ud->buildTime,   "%.0f"));

	return tooltip;
}


CBuilderCAI::CBuilderCAI():
	CMobileCAI(),
	ownerBuilder(nullptr),
	building(false),
	cachedRadiusId(0),
	cachedRadius(0),
	buildRetries(0),
	randomCounter(0),
	lastPC1(-1),
	lastPC2(-1),
	lastPC3(-1),
	range3D(true)
{}

CBuilderCAI::CBuilderCAI(CUnit* owner):
	CMobileCAI(owner),
	building(false),
	cachedRadiusId(0),
	cachedRadius(0),
	buildRetries(0),
	randomCounter(0),
	lastPC1(-1),
	lastPC2(-1),
	lastPC3(-1),
	range3D(owner->unitDef->buildRange3D)
{
	ownerBuilder = static_cast<CBuilder*>(owner);

	if (owner->unitDef->canRepair) {
		SCommandDescription c;

		c.id   = CMD_REPAIR;
		c.type = CMDTYPE_ICON_UNIT_OR_AREA;

		c.action    = "repair";
		c.name      = "Repair";
		c.tooltip   = c.name + ": Repairs another unit";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}
	else if (owner->unitDef->canAssist) {
		SCommandDescription c;

		c.id   = CMD_REPAIR;
		c.type = CMDTYPE_ICON_UNIT_OR_AREA;

		c.action    = "assist";
		c.name      = "Assist";
		c.tooltip   = c.name + ": Help build something";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canReclaim) {
		SCommandDescription c;

		c.id   = CMD_RECLAIM;
		c.type = CMDTYPE_ICON_UNIT_FEATURE_OR_AREA;

		c.action    = "reclaim";
		c.name      = "Reclaim";
		c.tooltip   = c.name + ": Sucks in the metal/energy content of a unit/feature\nand adds it to your storage";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canRestore && !mapDamage->Disabled()) {
		SCommandDescription c;

		c.id   = CMD_RESTORE;
		c.type = CMDTYPE_ICON_AREA;

		c.action    = "restore";
		c.name      = "Restore";
		c.tooltip   = c.name + ": Restores an area of the map to its original height";
		c.mouseicon = c.name;

		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	if (owner->unitDef->canResurrect) {
		SCommandDescription c;

		c.id   = CMD_RESURRECT;
		c.type = CMDTYPE_ICON_UNIT_FEATURE_OR_AREA;

		c.action    = "resurrect";
		c.name      = "Resurrect";
		c.tooltip   = c.name + ": Resurrects a unit from a feature";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}
	if (owner->unitDef->canCapture) {
		SCommandDescription c;

		c.id   = CMD_CAPTURE;
		c.type = CMDTYPE_ICON_UNIT_OR_AREA;

		c.action    = "capture";
		c.name      = "Capture";
		c.tooltip   = c.name + ": Captures a unit from the enemy";
		c.mouseicon = c.name;
		possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
	}

	for (const auto& bi: ownerBuilder->unitDef->buildOptions) {
		const std::string& name = bi.second;
		const UnitDef* ud = unitDefHandler->GetUnitDefByName(name);

		if (ud == nullptr) {
			string errmsg = "MOD ERROR: loading ";
			errmsg += name.c_str();
			errmsg += " for ";
			errmsg += owner->unitDef->name;
			throw content_error(errmsg);
		}

		{
			SCommandDescription c;

			c.id   = -ud->id; //build options are always negative
			c.type = CMDTYPE_ICON_BUILDING;

			c.action    = "buildunit_" + StringToLower(ud->name);
			c.name      = name;
			c.mouseicon = c.name;
			c.tooltip   = GetUnitDefBuildOptionToolTip(ud, c.disabled = (ud->maxThisUnit <= 0));

			buildOptions.insert(c.id);
			possibleCommands.push_back(commandDescriptionCache.GetPtr(std::move(c)));
		}
	}

	unitHandler.AddBuilderCAI(this);
}


bool CBuilderCAI::HasCurrentBuild() const
{
	return (ownerBuilder != nullptr && ownerBuilder->curBuild != nullptr);
}

bool CBuilderCAI::GetCurrentBuildCommandTag(unsigned int& commandTag) const
{
	if (!HasCurrentBuild())
		return false;

	const CUnit* currentBuild = ownerBuilder->curBuild;

	// KT1 hook (SPC-015): a mobile factory's product rides with it, away from the order's point
	if (building && KT1::ExpApi::Product(owner->unitDef->id, -currentBuild->unitDef->id)) {
		for (const Command& c: commandQue) {
			if (!KT1Product(c))
				continue;
			commandTag = c.GetTag();
			return true;
		}
		return false;
	}

	for (const Command& queuedCommand: commandQue) {
		BuildInfo queuedBuild;
		if (!queuedBuild.Parse(queuedCommand))
			continue;
		if (queuedBuild.def != currentBuild->unitDef)
			continue;
		if (queuedBuild.buildFacing != currentBuild->buildFacing)
			continue;
		if (CSolidObject::GetMapPosStatic(queuedBuild.pos, queuedBuild.GetXSize(), queuedBuild.GetZSize()) != currentBuild->mapPos)
			continue;

		commandTag = queuedCommand.GetTag();
		return true;
	}

	return false;
}

CBuilderCAI::~CBuilderCAI()
{
	RECOIL_DETAILED_TRACY_ZONE;
	CBuilderCaches::RemoveUnitFromReclaimers(owner);
	CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
	CBuilderCaches::RemoveUnitFromResurrecters(owner);
	unitHandler.RemoveBuilderCAI(this);
}

void CBuilderCAI::PostLoad()
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (const SCommandDescription* cd: possibleCommands) {
		if (cd->id < 0)
			buildOptions.insert(cd->id);
	}
	if (commandQue.empty())
		return;

	ownerBuilder = static_cast<CBuilder*>(owner);

	const Command& c = commandQue.front();

	if (buildOptions.find(c.GetID()) != buildOptions.end()) {
		build.Parse(c);
		build.pos = CGameHelper::Pos2BuildPos(build, true);
	}
}

float CBuilderCAI::GetBuildRange(const float targetRadius) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return (ownerBuilder->buildDistance + targetRadius);
}

bool CBuilderCAI::IsInBuildRange(const CWorldObject* obj) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const CWorldObject* at = KT1WorkAt(obj, commandQue);
	return IsInBuildRange(at->pos, KT1AssistRadius(*owner, *obj, *at, commandQue, range3D));
}

bool CBuilderCAI::IsInBuildRange(const float3& objPos, const float objRadius) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const float immDistSqr = f3SqDist(owner->pos, objPos);
	const float buildDist = GetBuildRange(objRadius);

	return (immDistSqr <= (buildDist * buildDist));
}



inline bool CBuilderCAI::MoveInBuildRange(const CWorldObject* obj, const bool checkMoveTypeForFailed)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const CWorldObject* at = KT1WorkAt(obj, commandQue);
	return MoveInBuildRange(at->pos, KT1AssistRadius(*owner, *obj, *at, commandQue, range3D), checkMoveTypeForFailed,
		GetBuildRange(KT1AssistRadius(*owner, *obj, *at, commandQue, range3D, false)));
}

bool CBuilderCAI::MoveInBuildRange(const float3& objPos, float objRadius, const bool checkMoveTypeForFailed, float standRange)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!IsInBuildRange(objPos, objRadius)) {
		// NOTE:
		//   ignore the fail-check if we are an aircraft, movetype code
		//   is unreliable wrt. setting it correctly and causes (landed)
		//   aircraft to discard orders
		const bool checkFailed = (checkMoveTypeForFailed && !owner->unitDef->IsAirUnit());
		// check if the AMoveType::Failed belongs to the same goal position
		const bool haveFailed = (owner->moveType->progressState == AMoveType::Failed && f3SqDist(owner->moveType->goalPos, objPos) > 1.0f);

		if (checkFailed && haveFailed) {
			// don't call SetGoal() it would reset moveType->progressState
			// and so later code couldn't check if the move command failed
			return false;
		}

		// too far away, start a move command
		const float goalRadius = GetBuildRange(objRadius) * 0.9f;
		// KT1 (path-loops): the build range follows the builder (KT1SiteRadius), so its radius changes a little every
		// update and the exact-radius check in SetGoal misses; a fresh StartMoving each update re-requests the path and
		// resets the move type's orbit guard. Keep the running move to the same point while its radius is within a square
		const AMoveType* mt = owner->moveType;
		if (mt->progressState == AMoveType::Active && mt->goalPos.SqDistance2D(objPos) < 1.0f && math::fabs(mt->GetGoalRadius() - goalRadius) < SQUARE_SIZE)
			return false;

		SetGoal(objPos, owner->pos, goalRadius);
		return false;
	}

	if (owner->unitDef->IsAirUnit()) {
		// KT1 hook: a hovering builder circles at this distance: that of a start, or it would back off once it works
		StopMoveAndKeepPointing(objPos, (standRange >= 0.0f ? standRange : GetBuildRange(objRadius)) * 0.9f, false);
	} else {
		StopMoveAndKeepPointing(owner->moveType->goalPos, GetBuildRange(objRadius) * 0.9f, false);
	}

	return true;
}


bool CBuilderCAI::IsBuildPosBlocked(const BuildInfo& bi, const CUnit** nanoFrame) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	CFeature* feature = nullptr;
	CGameHelper::BuildSquareStatus status = CGameHelper::TestUnitBuildSquare(bi, feature, owner->allyteam, true);

	// buildjob is a feature and it is finished already
	if (feature != nullptr && bi.def->isFeature && bi.def->wreckName == feature->def->name)
		return true;

	// open area, reclaimable feature or movable unit
	if (status != CGameHelper::BUILDSQUARE_BLOCKED)
		return false;

	// A passing unit can occupy the first slot in every cell of the frame.
	if (const auto* shared = KT1::Placement::SharedFrame(bi.def->id, owner->team, bi.pos.x, bi.pos.z, bi.buildFacing)) {
		if (!ownerBuilder->CanAssistUnit(shared, bi.def)) return true;
		if (nanoFrame != nullptr) *nanoFrame = shared;
		return false;
	}

	const CSolidObject* s = nullptr;
	const CUnit* u = nullptr;

	const int2 mins = CSolidObject::GetMapPosStatic(bi.pos, bi.GetXSize(), bi.GetZSize());
	const int2 maxs = mins + int2(bi.GetXSize(), bi.GetZSize());
	for (int z = mins.y; z < maxs.y; ++z) {
		for (int x = mins.x; x < maxs.x; ++x) {
			s = groundBlockingObjectMap.GroundBlocked(float3{
				static_cast<float>(x * SQUARE_SIZE),
				0.0f,
				static_cast<float>(z * SQUARE_SIZE) }
			);

			if (s == nullptr)
				continue;

			// just ourselves, does not count
			if (s == owner)
				continue;

			if (u = dynamic_cast<const CUnit*>(s), u == nullptr)
				continue;

			// figure out if object is soft- or hard-blocking
			if (u->beingBuilt) {
				// KT1 (BLD-005-B3): another army's nanoframe holds the site; the order drops at its start time
				if (!teamHandler.Ally(owner->allyteam, u->allyteam))
					return true;

				// we can't or don't want assist finishing the nanoframe
				// if a mobile unit blocks the position, wait until it is
				// finished & moved
				if (!ownerBuilder->CanAssistUnit(u, bi.def))
					continue;

				// unfinished nanoframe, assist it
				if (nanoFrame != nullptr && teamHandler.Ally(owner->allyteam, u->allyteam))
					*nanoFrame = u;

				return false; //be greedy here
			}
		}
	}

	// if a *unit* object is not present, then either
	// there is a feature or the terrain is unsuitable
	// (in the former case feature must be reclaimable)
	if (u == nullptr)
		return (feature == nullptr || !feature->isReclaimable);

	// unit blocks the pos, can it move away?
	return (u->immobile);
}



inline bool CBuilderCAI::OutOfImmobileRange(const Command& cmd) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// builder can move
	if (owner->unitDef->canmove)
		return false;

	// not an internal object-targeted command
	if (!cmd.IsInternalOrder() || (cmd.GetNumParams() != 1))
		return false;

	const int objID = cmd.GetParam(0);
	const CWorldObject* obj = unitHandler.GetUnit(objID);

	if (obj == nullptr) {
		// features don't move, but maybe the unit was transported?
		obj = featureHandler.GetFeature(objID - unitHandler.MaxUnits());

		if (obj == nullptr)
			return false;
	}

	switch (cmd.GetID()) {
		case CMD_REPAIR:
		case CMD_RECLAIM:
		case CMD_RESURRECT:
		case CMD_CAPTURE: {
			if (!IsInBuildRange(obj))
				return true;

			break;
		}
	}

	return false;
}


float CBuilderCAI::GetBuildOptionRadius(const UnitDef* ud, int cmdId)
{
	RECOIL_DETAILED_TRACY_ZONE;
	float radius = cachedRadius;

	if (cachedRadiusId != cmdId) {
		radius = ud->GetModelRadius();
		cachedRadius = radius;
		cachedRadiusId = cmdId;
	}

	return radius;
}


void CBuilderCAI::CancelRestrictedUnit()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (owner->team == gu->myTeam) {
		LOG_L(L_WARNING, "%s: Build failed, unit type limit reached", owner->unitDef->humanName.c_str());
		eventHandler.LastMessagePosition(owner->pos);
	}
	StopMoveAndFinishCommand();
}


void CBuilderCAI::GiveCommandReal(const Command& c, bool fromSynced)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!AllowedCommand(c, fromSynced))
		return;

	// don't guard yourself
	if ((c.GetID() == CMD_GUARD) &&
	    (c.GetNumParams() == 1) && ((int)c.GetParam(0) == owner->id)) {
		return;
	}

	if (KT1MobileFactory() && (c.GetID() >= 0 || KT1Product(c))) {   // KT1 hook: SPC-015 R1
		if (c.GetID() >= 0 || buildOptions.find(c.GetID()) != buildOptions.end())
			KT1GiveMobileFactory(c, fromSynced);
		return;
	}

	if (buildOptions.find(c.GetID()) != buildOptions.end()) {
		if (c.GetNumParams() < 3)
			return;

		BuildInfo bi;
		bi.pos = c.GetPos(0);

		if (c.GetNumParams() == 4)
			bi.buildFacing = abs((int)c.GetParam(3)) % NUM_FACINGS;

		bi.def = unitDefHandler->GetUnitDefByID(-c.GetID());
		bi.pos = CGameHelper::Pos2BuildPos(bi, true);

		// We are a static building, check if the buildcmd is in range
		if (!owner->unitDef->canmove) {
			if (!IsInBuildRange(bi.pos, GetBuildOptionRadius(bi.def, c.GetID())))
				return;
		}

		const CUnit* nanoFrame = nullptr;

		// check if the buildpos is blocked
		if (IsBuildPosBlocked(bi, &nanoFrame))
			return;

		// if it is a nanoframe help to finish it
		if (nanoFrame != nullptr) {
			Command c2(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, nanoFrame->id);
			CMobileCAI::GiveCommandReal(c2, fromSynced);
			CMobileCAI::GiveCommandReal(c, fromSynced);
			return;
		}
	} else {
		if (c.GetID() < 0)
			return;
	}

	CMobileCAI::GiveCommandReal(c, fromSynced);
}


// a work order (build, repair, capture, guard, restore, reclaim, resurrect), and whether its target or site is out of
// build range. Pure IsInBuildRange only: MoveInBuildRange would set a goal
bool CBuilderCAI::KT1WorkOrder(const Command& c, bool& outOfRange) const
{
	const CWorldObject* target = nullptr;
	float3 targetPos;
	float targetRadius = 0.0f;
	bool havePos = false;
	bool work = false;
	const int cmd = c.GetID();

	if (cmd < 0) {
		work = true;

		BuildInfo bi;
		if (bi.Parse(c) && bi.def != nullptr) {
			if (!SupComBuildSnap::Fine(bi.def)) {
				bi.pos.x = math::floor(c.GetParam(0) / SQUARE_SIZE) * SQUARE_SIZE;
				bi.pos.z = math::floor(c.GetParam(2) / SQUARE_SIZE) * SQUARE_SIZE;
			}

			float radius = bi.def->buildeeBuildRadius;
			if (radius < 0.f) {
				auto* model = bi.def->LoadModel();
				radius = std::max(0.f, model->radius);
			}

			targetPos = CGameHelper::Pos2BuildPos(bi, true);
			targetRadius = KT1SiteRadius(*owner, *bi.def, bi.buildFacing, targetPos, range3D, radius);
			havePos = true;
		}
	} else if (cmd == CMD_REPAIR || cmd == CMD_CAPTURE || cmd == CMD_GUARD) {
		work = true;

		if (c.GetNumParams() == 1 || c.GetNumParams() == 5 || cmd == CMD_GUARD)
			target = unitHandler.GetUnit(c.GetParam(0));
		else if (c.GetNumParams() == 4) {
			// area repair/capture: the area centre and radius stand in for a target
			targetPos = c.GetPos(0);
			targetRadius = c.GetParam(3);
			havePos = true;
		}
	} else if (cmd == CMD_RESTORE) {
		if (c.GetNumParams() >= 4) {
			work = true;
			targetPos = float3(c.GetParam(0), CGround::GetHeightReal(c.GetParam(0), c.GetParam(2)), c.GetParam(2));
			targetRadius = std::min(c.GetParam(3), 200.0f) * 0.7f;
			havePos = true;
		}
	} else if (cmd == CMD_RECLAIM || cmd == CMD_RESURRECT) {
		work = true;

		if (c.GetNumParams() == 4) {
			// area reclaim/resurrect: the area centre and radius stand in for a target
			targetPos = c.GetPos(0);
			targetRadius = c.GetParam(3);
			havePos = true;
		} else if (c.GetNumParams() == 1 || c.GetNumParams() == 5) {
			const int signedId = static_cast<int>(c.GetParam(0));

			if (signedId >= 0) {
				const unsigned int uid = static_cast<unsigned int>(signedId);

				if (uid >= unitHandler.MaxUnits())
					target = featureHandler.GetFeature(uid - unitHandler.MaxUnits());
				else
					target = unitHandler.GetUnit(uid);
			}
		}
	}

	outOfRange = work && ((target != nullptr && !IsInBuildRange(target)) || (havePos && !IsInBuildRange(targetPos, targetRadius)));
	return work;
}

// KT1 hook: a reclaim order on one unit, not on a wreck or prop
static bool KT1ReclaimsUnit(const Command& c)
{
	return c.GetID() == CMD_RECLAIM && c.GetNumParams() == 1 && c.GetParam(0) >= 0.0f
		&& static_cast<unsigned int>(c.GetParam(0)) < unitHandler.MaxUnits();
}

// KT1 hook: PARITY:faf-re CUnitReclaimTask.cpp:698-726, a pause holds the reclaim of a prop only
bool CBuilderCAI::KT1PausedOnUnitReclaim(int unitID) const
{
	if (commandQue.size() < 2 || commandQue.front().GetID() != CMD_WAIT || commandQue.front().GetNumParams() != 0)
		return false;

	const Command& next = commandQue[1];
	return KT1ReclaimsUnit(next) && static_cast<int>(next.GetParam(0)) == unitID;
}

// DS-000202 (PARITY:faf-re Unit::SetPaused): pause holds a builder's work, not its movement
bool CBuilderCAI::KT1RunsWhilePaused(const Command& c) const
{
	bool outOfRange = false;
	const bool work = KT1WorkOrder(c, outOfRange);
	switch (c.GetID()) {
		case CMD_MOVE: case CMD_PATROL: case CMD_FIGHT: case CMD_ATTACK: case CMD_LOAD_ONTO:
		case CMD_GUARD:   // the follow half only, see SlowUpdate
			return KT1::Core::Orders::RunsWhilePaused(true, false, false);
		default:
			return KT1::Core::Orders::RunsWhilePaused(false, work, outOfRange, KT1ReclaimsUnit(c));
	}
}

// The pause is a plain CMD_WAIT at the queue front. Every reader of the pause finds it there; only this update runs the
// order behind it, as far as that order moves the unit.
bool CBuilderCAI::KT1PausedUpdate()
{
	if (kt1PauseLifted || commandQue.size() < 2 || commandQue.front().GetID() != CMD_WAIT || commandQue.front().GetNumParams() != 0)
		return false;

	const Command wait = commandQue.front();
	commandQue.pop_front();
	kt1PauseLifted = true;
	SlowUpdate();
	kt1PauseLifted = false;
	if (commandQue.empty() || commandQue.front().GetID() != CMD_WAIT)
		commandQue.KT1PutBack(wait); // the same order still: a click finds it by the tag it read
	return true;
}


void CBuilderCAI::SlowUpdate()
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (gs->paused) // Commands issued may invoke SlowUpdate when paused
		return;

	const bool aboard = owner->GetTransporter() != nullptr;
	if (KT1::Core::Lifecycle::HeldAboard(owner->IsStunned(), aboard) || (owner->IsStunned() && commandQue.empty()))
		return;

	// CMD-001 R3-R5: orders during the descent enter the queue, but an
	// in-range build or repair can otherwise begin without any movement.
	if (owner->UsingScriptMoveType() && KT1::Doors::ParamOf(*owner, "cmd_arriving", 0.0f) != 0.0f)
		return;

	if (commandQue.empty()) {
		if (!kt1PauseLifted)
			CMobileCAI::SlowUpdate();
		return;
	}

	if (owner->beingBuilt)
		return;

	if (KT1PausedUpdate())   // KT1 hook: DS-000202
		return;

	if (KT1MobileFactory()) {   // KT1 hook: SPC-015 R1
		KT1OrdersFirst();
		if (!kt1PauseLifted && !kt1KeepProduct && commandQue.front().GetID() != CMD_WAIT)
			KT1BuildBeside();
		if (commandQue.empty() || KT1Product(commandQue.front()))
			return;
	}

	Command& c = commandQue.front();

	// KT1 parity (RR-6): a stunned builder runs only work it can reach; any other order waits for the stun's end. A mobile
	// factory's products went on above
	if (owner->IsStunned()) {
		bool outOfRange = false;
		const bool work = KT1WorkOrder(c, outOfRange) && !outOfRange;
		if (!KT1::Core::Lifecycle::OrdersRun(true, aboard, false, work))
			return;
	}

	// KT1 hook: AbortNav (03-090): the move serving this order was aborted. A plain
	// move ends here too (the default branch below would reach the same end through
	// CMobileCAI::Execute); patrol/fight keep their order for next tick. For a work
	// order (build, repair, guard-assist, capture, reclaim, resurrect) the move is a
	// sub-task: out of build range the order ends, in range the executor below starts
	// the work this tick. Pure IsInBuildRange only -- MoveInBuildRange would re-goal.
	// (CMD_RESTORE mirrors ExecuteRestore below.)
	if (abortedMove) {
		const int cmd = c.GetID();

		if (cmd == CMD_MOVE) {
			abortedMove = false;
			StopMoveAndFinishCommand();
			return;
		}
		if (cmd == CMD_PATROL || cmd == CMD_FIGHT) {
			abortedMove = false;
			StopMove();
			return;
		}

		bool outOfRange = false;

		if (KT1WorkOrder(c, outOfRange)) {
			abortedMove = false;

			if (outOfRange) {
				StopMoveAndFinishCommand();
				return;
			}
		}
	}

	if (OutOfImmobileRange(c)) {
		FinishCommand();
		return;
	}

	// KT1 hook: DS-000202, a paused builder walks but does not work
	if (kt1PauseLifted) {
		if (!KT1RunsWhilePaused(c))
			return;
		if (c.GetID() == CMD_GUARD) {
			const CUnit* guardee = unitHandler.GetUnit(c.GetParam(0));
			if (guardee == nullptr || guardee == owner || UpdateTargetLostTimer(guardee->id) == 0
			    || KT1::Core::Orders::GuardEndsAboard(guardee->GetTransporter() != nullptr, guardee->beingBuilt)) {
				StopMoveAndFinishCommand();
				return;
			}
			if (owner->unitDef->canGuard)
				MoveInBuildRange(guardee);
			return;
		}
	}

	if (KT1::FormationMoves::WaitsForRow(owner))   // KT1 hook (MO2b): a group sets off row by row
		return;

	switch (c.GetID()) {
		case CMD_STOP:      { ExecuteStop(c);      return; }
		case CMD_REPAIR:    { ExecuteRepair(c);    return; }
		case CMD_CAPTURE:   { ExecuteCapture(c);   return; }
		case CMD_GUARD:     { ExecuteGuard(c);     return; }
		case CMD_RECLAIM:   { ExecuteReclaim(c);   return; }
		case CMD_RESURRECT: { ExecuteResurrect(c); return; }
		case CMD_PATROL:    { ExecutePatrol(c);    return; }
		case CMD_FIGHT:     { ExecuteFight(c);     return; }
		case CMD_RESTORE:   { ExecuteRestore(c);   return; }
		default: {
			if (c.GetID() < 0) {
				ExecuteBuildCmd(c);
			} else {
				CMobileCAI::SlowUpdate();
			}

			return;
		}
	}
}


void CBuilderCAI::ReclaimFeature(CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canReclaim || !f->isReclaimable) {
		// FIXME user shouldn't be able to queue buildings on top of features
		// in the first place (in this case).
		StopMoveAndFinishCommand();
	} else {
		const uint32_t site = (!commandQue.empty() && commandQue.front().GetID() < 0) ? commandQue.front().GetTag() : 0;
		commandQue.push_front(Command(CMD_RECLAIM, 0, f->id + unitHandler.MaxUnits()));
		commandQue.front().SetKT1Works(site); // KT1 hook DS-000042: it goes with the building's order
		// this assumes that the reclaim command can never return directly
		// without having reclaimed the target
		SlowUpdate();
	}
}


// KT1 hook (SPC-015 R1): a mobile factory drives and builds at the same time. PARITY: lua/defaultcomponents.lua:858-908 and
// lua/ui/game/construction.lua:1447-1456: the original's factory is a second unit on the vehicle with a queue of its own.
// Ours is one unit with one queue: the vehicle's orders in front, the products behind them, each part in its own order.
bool CBuilderCAI::KT1MobileFactory()
{
	if (kt1Mobile < 0)
		kt1Mobile = KT1::ExpApi::MobileFactory(owner->unitDef->id);
	return (kt1Mobile > 0);
}

bool CBuilderCAI::KT1Product(const Command& c) const
{
	return (c.GetID() < 0 && KT1::ExpApi::Product(owner->unitDef->id, c.GetID()));
}

CCommandQueue::iterator CBuilderCAI::KT1NextProduct()
{
	return std::find_if(commandQue.begin(), commandQue.end(), [this](const Command& c) { return KT1Product(c); });
}

bool CBuilderCAI::KT1Producing()
{
	return (KT1MobileFactory() && (building || KT1NextProduct() != commandQue.end()));
}

void CBuilderCAI::KT1OrdersFirst()
{
	std::stable_partition(commandQue.begin(), commandQue.end(), [this](const Command& c) { return !KT1Product(c); });
}

// The build itself goes on in CBuilder::Update whatever the front order is; here the next product starts and a made one
// leaves the queue
void CBuilderCAI::KT1BuildBeside()
{
	const auto next = KT1NextProduct();
	if (next == commandQue.end())
		return;

	const auto finish = [this, next]() {
		building = false;
		if (next == commandQue.begin()) {
			FinishCommand();
			return;
		}
		const Command done = *next;
		commandQue.erase(next);
		if (repeatOrders && !done.IsInternalOrder())
			commandQue.push_back(done);
		eoh->CommandFinished(*owner, done);
		eventHandler.UnitCmdDone(owner, done);
	};

	using KT1::Core::Exp::ProductStep;
	const CUnit* made = ownerBuilder->curBuild;
	switch (KT1::Core::Exp::NextProductStep(building, made != nullptr, made != nullptr && made->beingBuilt, KT1::ExpApi::LettingOut(owner->id))) {
		case ProductStep::Make:
		case ProductStep::Wait:
			return;
		case ProductStep::LetGo:
			if (made != nullptr)
				ownerBuilder->StopBuild();
			finish();
			return;
		case ProductStep::Start:
			break;
	}

	const UnitDef* product = unitDefHandler->GetUnitDefByID(-next->GetID());
	const BuildInfo info(product, owner->pos, GetFacingFromHeading(owner->heading));
	const auto [allow, drop] = eventHandler.AllowUnitCreation(product, owner, &info);
	if (!allow) {
		if (drop)
			finish();
		return;
	}
	if (teamHandler.Team(owner->team)->AtUnitLimit())
		return;

	bool limitReached = false;
	if (ownerBuilder->KT1StartProduct(product, info.buildFacing, limitReached))
		building = true;
	else if (limitReached)
		finish();
}

void CBuilderCAI::KT1Resume(int product)
{
	commandQue.clear();   // a stunned maker has not run its stop: left queued it would take the product later
	building = true;      // before the order: an idle factory would start a second one over the kept product
	GiveCommand(Command(-product));
	if (KT1NextProduct() == commandQue.end()) {   // refused: the product is lost, as where the original cannot build it
		ownerBuilder->StopBuild();
		building = false;
		return;
	}
	GiveCommand(Command(CMD_WAIT));
}

void CBuilderCAI::KT1GiveMobileFactory(const Command& c, bool fromSynced)
{
	// the original's factory queue only ever grows by a build order; what the vehicle does stays as it is
	if (KT1Product(c)) {
		Command queued = c;
		queued.SetOpts(c.GetOpts() | SHIFT_KEY);
		CMobileCAI::GiveCommandReal(queued, fromSynced);
		return;
	}

	const auto next = KT1NextProduct();
	const int id = c.GetID();
	if (next == commandQue.end() || id == CMD_STOP || id == CMD_WAIT) {
		CMobileCAI::GiveCommandReal(c, fromSynced);
		return;
	}

	const bool outer = kt1KeepProduct;
	if (id == CMD_INSERT || id == CMD_REMOVE) {
		// the product in the making goes on unless its own order is taken out
		const unsigned int made = next->GetTag();
		const bool making = building;
		kt1KeepProduct = true;
		CMobileCAI::GiveCommandReal(c, fromSynced);
		kt1KeepProduct = outer;
		if (making && building && std::none_of(commandQue.begin(), commandQue.end(), [made](const Command& q) { return q.GetTag() == made; }))
			InterruptWork();
		return;
	}

	// an order for the vehicle: taken as if the products were not there
	std::vector<Command> products;
	for (auto it = commandQue.begin(); it != commandQue.end(); ) {
		if (!KT1Product(*it)) { ++it; continue; }
		products.push_back(*it);
		it = commandQue.erase(it);
	}
	kt1KeepProduct = true;
	CMobileCAI::GiveCommandReal(c, fromSynced);
	kt1KeepProduct = outer;
	for (const Command& p: products)
		commandQue.KT1PutLast(p);
}


void CBuilderCAI::InterruptWork()
{
	if (kt1KeepProduct && building)
		return;
	building = false;
	ownerBuilder->StopBuild();
}


void CBuilderCAI::FinishCommand()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1 10-033, 10-057: a removed work order releases its target before
	// the next order starts, including a repair or reclaim removed with SHIFT.
	if (kt1RemovingFront)
		InterruptWork();
	buildRetries = 0;
	kt1StandUnit = -1;
	CMobileCAI::FinishCommand();
}


void CBuilderCAI::ExecuteStop(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	building = false;
	ownerBuilder->StopBuild();
	CMobileCAI::ExecuteStop(c);
}


// PARITY:faf-re CUnitMobileBuildTask.cpp:512-516, Unit.cpp:15982-16040: the spot a builder walks to is its own from the order on. A walk that ended
// any other way (a new order, a stop) holds nothing
bool CBuilderCAI::KT1StandHeld(float& x, float& z, float& hx, float& hz) const
{
	const AMoveType* mt = owner->moveType;
	if (kt1StandState != 1 || mt->progressState != AMoveType::Active || mt->goalPos.SqDistance2D(kt1Stand) > 1.0f)
		return false;
	x = kt1Stand.x;
	z = kt1Stand.z;
	hx = (owner->unitDef->canfly ? 1 : owner->unitDef->kt1CellsX) * SQUARE_SIZE * 0.5f;
	hz = (owner->unitDef->canfly ? 1 : owner->unitDef->kt1CellsZ) * SQUARE_SIZE * 0.5f;
	return true;
}

// KT1 hook (BLD-005 R7), the original's mobile build task (Preparing, then the unit's PrepareMove): before it builds a
// structure, a ground builder whose box touches the site's skirt, or that is out of range, walks once to the free spot
// nearest it in the first square ring round the site with its box clear of the skirt grown by a square. It never stands
// where the structure or its skirt goes, so its own buildings never wall it in. True: still walking there
// A builder that flies does the same (CUnitRepairTask.cpp:436-471, CUnitMobileBuildTask.cpp:470-521, Unit.cpp:15538-15580: PrepareMove
// takes it for a ground unit), to within a quarter of a map unit (CUnitMotion.cpp:50, 1708); with no free spot it flies over the site
bool CBuilderCAI::KT1StandWalk(const UnitDef* def, const float3& pos, int facing, float objRadius, bool clear)
{
	if (kt1StandState == 2)
		return false;

	const UnitDef* ud = owner->unitDef;
	const bool flies = ud->canfly;
	if (!ud->canmove || (!flies && owner->moveDef == nullptr) || !def->IsImmobileUnit()) {
		kt1StandState = 2;
		return false;
	}

	if (kt1StandState == 1) {
		const AMoveType* mt = owner->moveType;
		// a flier passes its spot at some speed between two looks; the original looks every tick
		const float gap = flies? KT1::Core::Placement::SqGapPassed(kt1StandFrom.x, kt1StandFrom.z, owner->pos.x, owner->pos.z, kt1Stand.x, kt1Stand.z): owner->pos.SqDistance2D(kt1Stand);
		const bool getsOn = KT1::Core::Placement::GetsOn(owner->pos.SqDistance2D(kt1StandFrom));
		if (getsOn)
			kt1StandFrame = gs->frameNum;
		if (getsOn || flies)
			kt1StandFrom = owner->pos;
		// a walk the move type ended (arrived, failed or stopped), or one a crowd keeps in its place for 10 s: a long walk
		// goes on to its end (measured 2026-12-25: a commander 32 map units off stops 6.4 from the site's middle; ours stopped after 10 s, at 14)
		const bool ended = mt->progressState != AMoveType::Active || mt->goalPos.SqDistance2D(kt1Stand) > 1.0f;
		const bool there = KT1::Core::Placement::AtStand(gap, KT1::Core::Move::InGoalCell(kt1Stand.x - owner->pos.x, kt1Stand.z - owner->pos.z, SQUARE_SIZE), flies, ended);
		const bool late = gs->frameNum - kt1StandFrame > 10 * GAME_SPEED;
		if (!there && !ended && !late)
			return true;

		// the original re-runs PrepareMove while the builder is not in place: a walk a crowd or a new building
		// cut short chooses its spot again, a few times, before the build approach takes over
		if (there || kt1StandTries >= 3) {
			kt1StandState = 2;
			return false;
		}
		++kt1StandTries;
		kt1StandState = 0;
	}

	float x1 = 0.0f, z1 = 0.0f, x2 = 0.0f, z2 = 0.0f;
	if (!KT1::Placement::SiteSkirt(def->id, pos.x, pos.z, facing, x1, z1, x2, z2)) {
		kt1StandState = 2;
		return false;
	}

	const int sizeX = flies ? 1 : ud->kt1CellsX;   // an engineer takes one cell, not the two squares the engine stores. PARITY: UEA0001_unit.bp:86-90, XEA3204_unit.bp: the builders that fly take one cell
	const int sizeZ = flies ? 1 : ud->kt1CellsZ;
	const float hx = sizeX * SQUARE_SIZE * 0.5f;
	const float hz = sizeZ * SQUARE_SIZE * 0.5f;
	const float3& p = owner->pos;
	// the original's test: the builder's box touches the skirt (edges included), or the site is out of range; a repair has only the second
	// (CUnitRepairTask.cpp:449)
	const bool touches = clear && (p.x - hx <= x2 && x1 <= p.x + hx && p.z - hz <= z2 && z1 <= p.z + hz);
	if (!touches && IsInBuildRange(pos, objRadius)) {
		kt1StandState = 2;
		return false;
	}

	// ring centre on the builder's grid: its low edge on the nearest square line, a tie to the even one (Unit.cpp:15588-15597)
	const auto onGrid = [](float v, int size) { return KT1::Core::Placement::SnapSquareLine(v, size); };
	const CUnit* self = owner;
	const int thread = ThreadPool::GetThreadNum();
	// the spots other builders are on their way to (Unit::CanReserveOgridRect); asked as a set, so their order does not matter
	std::vector<KT1::Core::Placement::Rect> held;
	for (const auto& [id, cai]: unitHandler.GetBuilderCAIs()) {
		float x = 0.0f, z = 0.0f, ox = 0.0f, oz = 0.0f;
		if (cai != this && cai->KT1StandHeld(x, z, ox, oz))
			held.push_back(KT1::Core::Placement::Around(x, z, KT1::Core::Placement::Half{ox, oz}));
	}
	// the original: the footprint fits, nothing parked there (COORDS_CanMoveAt), no other builder on its way there
	const auto isFree = [&](float x, float z) {
		if (KT1::Core::Placement::SpotHeld(x, z, KT1::Core::Placement::Half{hx, hz}, held))
			return false;
		if (flies) {   // DESIGN: the slope of the spot is not asked
			if (x < 0.0f || z < 0.0f || x >= mapDims.mapx * SQUARE_SIZE || z >= mapDims.mapy * SQUARE_SIZE || CGround::GetHeightReal(x, z) < 0.0f)
				return false;
			const CUnit* u = dynamic_cast<const CUnit*>(groundBlockingObjectMap.GroundBlocked(static_cast<int>(x / SQUARE_SIZE), static_cast<int>(z / SQUARE_SIZE)));
			return u == nullptr || (!u->immobile && u->beingBuilt);   // COORDS_CanMoveAt, Unit.cpp:129-262
		}
		const MoveDef& md = *owner->moveDef;
		const int sx0 = static_cast<int>(math::floor((x - hx) / SQUARE_SIZE + 0.5f));
		const int sz0 = static_cast<int>(math::floor((z - hz) / SQUARE_SIZE + 0.5f));
		for (int sz = sz0; sz < sz0 + sizeZ; ++sz) {
			for (int sx = sx0; sx < sx0 + sizeX; ++sx) {
				if (sx < 0 || sz < 0 || sx >= mapDims.mapx || sz >= mapDims.mapy)
					return false;
				if (CMoveMath::GetPosSpeedMod(md, sx, sz) <= 0.0f)
					return false;
				const CMoveMath::BlockType b = CMoveMath::IsBlockedNoSpeedModCheck(md, sx, sz, self, thread);
				if ((b & CMoveMath::BLOCK_STRUCTURE) != 0 || (b & CMoveMath::BLOCK_MOBILE) != 0 || (b & CMoveMath::BLOCK_MOBILE_BUSY) != 0)
					return false;
			}
		}
		return true;
	};

	float sx = 0.0f, sz = 0.0f;
	if (!KT1::Placement::StandSpot(def->id, pos.x, pos.z, facing,
			onGrid(pos.x, sizeX), onGrid(pos.z, sizeZ), hx, hz, p.x, p.z, isFree, sx, sz)) {
		if (!flies) {
			kt1StandState = 2;
			return false;
		}
		sx = pos.x;
		sz = pos.z;
	}

	kt1Stand = float3(sx, CGround::GetHeightReal(sx, sz), sz);
	kt1StandState = 1;
	kt1StandFrame = gs->frameNum;
	kt1StandFrom = owner->pos;
	SetGoal(kt1Stand, owner->pos, SQUARE_SIZE * (flies ? 0.25f : 0.5f));
	return true;
}

void CBuilderCAI::ExecuteBuildCmd(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (buildOptions.find(c.GetID()) == buildOptions.end())
		return;

	if (inCommand == CMD_STOP) {
		BuildInfo bi;

		// note:
		//   need at least 3 parameters or BuildInfo will fail to parse
		//   this usually indicates a malformed command inserted by Lua
		//   (most common with patrolling pseudo-factory hubs)
		if (!bi.Parse(c)) {
			StopMoveAndFinishCommand();
			return;
		}

		#if 1
		// snap build-position to multiples of SQUARE_SIZE
		// supcom: not for a fine kind (supcom_footprint_squares): Pos2BuildPos snaps its raw position (BLD-001 v10 R10); flooring first
		// turns a site on a half square (1100) into a tie (1096) that the even-line rule then sends 8 elmos down
		if (!SupComBuildSnap::Fine(bi.def)) {
			bi.pos.x = math::floor(c.GetParam(0) / SQUARE_SIZE) * SQUARE_SIZE;
			bi.pos.z = math::floor(c.GetParam(2) / SQUARE_SIZE) * SQUARE_SIZE;
		}
		#endif

		// KT1 hook (BP1b): what obstructs a structure's footprint goes first, the nearest to the builder before the farther
		// ones; the engine's test names whichever blocks the last square it reads
		CFeature* f = nullptr;
		if (!KT1::Placement::ClearsSite(bi.def->id, owner->id, owner->team, bi.pos.x, bi.pos.z, bi.buildFacing, f))
			CGameHelper::TestUnitBuildSquare(bi, f, owner->allyteam, true);

		if (f != nullptr) {
			if (!bi.def->isFeature || bi.def->wreckName != f->def->name) {
				ReclaimFeature(f);
			} else {
				StopMoveAndFinishCommand();
			}
			return;
		}

		// <build> is never parsed (except in PostLoad) so just copy it
		build = bi;
		// snap to the position the build will actually use, so the early check
		// below tests the same footprint the rest of this function does
		build.pos = CGameHelper::Pos2BuildPos(build, true);
		inCommand = c.GetID();
		kt1StandState = 0;   // KT1 BLD-005 R7: a new order chooses its own stand spot
		kt1StandTries = 0;
		kt1StandUnit = -1;

		// One-time early check: if repeating the order (or first run), skip immediately if now blocked
		if (IsBuildPosBlocked(build)) {
			KT1::Placement::StartBlocked(build.def->id, owner->id, owner->team, build.pos.x, build.pos.z, build.buildFacing);   // KT1 hook: BLD-004 R3, R4
			StopMoveAndFinishCommand();
			return;
		}
	}

	// guard against dangling non-build commands
	if (inCommand >= CMD_STOP)
		return;

	assert(build.def != nullptr);
	assert(build.def->id == -c.GetID() && build.def->id != 0);

	float objRadius = build.def->buildeeBuildRadius;
	if (objRadius < 0.f) {
		auto* model = build.def->LoadModel();
		objRadius = std::max(0.f, model->radius);
	}
	objRadius = KT1SiteRadius(*owner, *build.def, build.buildFacing, build.pos, range3D, objRadius, building);

	if (building) {
		// keep moving until 3D distance to buildPos is LEQ our buildDistance
		MoveInBuildRange(build.pos, objRadius, false, GetBuildRange(KT1SiteRadius(*owner, *build.def, build.buildFacing, build.pos, range3D, objRadius)));

		if (ownerBuilder->curBuild == nullptr && !ownerBuilder->terraforming) {
			building = false;
			StopMoveAndFinishCommand();
		}

		return;
	}

	// KT1 hook (BLD-005 R7): first walk to where the builder stands, clear of the site's skirt
	if (KT1StandWalk(build.def, build.pos, build.buildFacing, objRadius, true))
		return;

	// keep moving until 3D distance to buildPos is LEQ our buildDistance
	if (MoveInBuildRange(build.pos = CGameHelper::Pos2BuildPos(build, true), objRadius, true)) {
		if (IsBuildPosBlocked(build)) {
			KT1::Placement::StartBlocked(build.def->id, owner->id, owner->team, build.pos.x, build.pos.z, build.buildFacing);   // KT1 hook: BLD-004 R3, R4
			StopMoveAndFinishCommand();
			return;
		}

		const auto [allow, drop] = eventHandler.AllowUnitCreation(build.def, owner, &build);
		if (!allow) {
			if (drop)
				StopMoveAndFinishCommand();
			return;
		}

		if (teamHandler.Team(owner->team)->AtUnitLimit())
			return;

		CFeature* f = nullptr;

		bool inWaitStance = false;
		bool limitReached = false;

		if (ownerBuilder->StartBuild(build, f, inWaitStance, limitReached) || (++buildRetries > 30)) {
			building = true;
			return;
		}

		// we can't reliably check if the unit-limit has been reached until
		// the builder has reached the construction site, which is somewhat
		// annoying (since greyed-out icons can still be clicked, etc)
		if (limitReached) {
			CancelRestrictedUnit();
			StopMove();
			return;
		}

		if (f != nullptr && (!build.def->isFeature || build.def->wreckName != f->def->name)) {
			inCommand = CMD_STOP;
			ReclaimFeature(f);
			return;
		}

		if (!inWaitStance) {
			// KT1 RR-13: no push of the units on the site, allies' too: AllowUnitCreation above has asked the army's own at rest to
			// go and waits for the others (Rules/Placement, BLD-001 R5)
			NonMoving();
			return;
		}

		return;
	}

	if (owner->moveType->progressState == AMoveType::Failed) {
		if (++buildRetries > 5) {
			StopMoveAndFinishCommand();
			return;
		}
	}

	// we are on the way to the buildpos, meanwhile it can happen
	// that another builder already finished our buildcmd or blocked
	// the buildpos with another building (skip our buildcmd then)
	if ((++randomCounter % 5) == 0) {
		if (IsBuildPosBlocked(build)) {
			KT1::Placement::StartBlocked(build.def->id, owner->id, owner->team, build.pos.x, build.pos.z, build.buildFacing);   // KT1 hook: BLD-004 R3, R4
			StopMoveAndFinishCommand();
			return;
		}
	}
}


bool CBuilderCAI::TargetInterceptable(const CUnit* unit, float targetSpeed) {
	RECOIL_DETAILED_TRACY_ZONE;
	// if the target is moving away at a higher speed than we can manage, there is little point in chasing it
	const float maxSpeed = owner->moveType->GetMaxSpeed();
	if (targetSpeed <= maxSpeed)
		return true;
	const float3 unitToPos = unit->pos - owner->pos;
	return (unitToPos.dot2D(unit->speed) <= unitToPos.Length2D() * maxSpeed);
}


// KT1 hook: OR9b, what a player's order on one unit does when that unit drives (Core/Builders/WorkTarget.h). A guard's or
// patrol's own step, an area order's and help for a site follow as before
KT1::Core::Builders::WorkStep CBuilderCAI::KT1WorkStep(const Command& c, const CUnit* unit, KT1::Core::Builders::WorkOn kind, bool working)
{
	using namespace KT1::Core::Builders;
	if (c.IsInternalOrder() || c.GetNumParams() != 1 || unit->beingBuilt)
		return WorkStep::Go;

	const AMoveType* mt = owner->moveType;
	const auto side = [](const CUnit* u) { return u->unitDef->kt1ReachSide / SQUARE_SIZE; };   // a square is a map unit
	WorkTargetFacts f;
	f.first = (kt1WorkTag != c.GetTag());
	f.walking = (mt->progressState == AMoveType::Active && owner->pos.SqDistance2D(mt->goalPos) > Square(mt->GetGoalRadius() + SQUARE_SIZE));
	f.shifted = (unit->pos.SqDistance2D(kt1WorkPos) > 1.0f);
	f.inReach = IsInBuildRange(unit);
	f.working = working;
	f.refused = (kind == WorkOn::Repair && RepairRefused(KT1::Builders::RepairFactsOf(*unit, !KT1::Core::Orders::StandsStill(unit->speed.x, unit->speed.z))));
	f.gap = owner->pos.distance2D(unit->pos) / SQUARE_SIZE - side(owner) - side(unit);

	const WorkStep step = NextWorkStep(kind, f);
	if (step == WorkStep::Go) {
		kt1WorkTag = c.GetTag();
		kt1WorkPos = unit->pos;
	}
	return step;
}


// KT1 hook (BP3a, NeedToFaceTargetToBuild): before its repair starts, such a unit turns on the spot until its nose points at the
// target (CUnitRepairTask.cpp:514-541). True: it does, or need not
bool CBuilderCAI::KT1FacesRepair(const CUnit* unit)
{
	if (!owner->unitDef->kt1FaceToRepair || ownerBuilder->curBuild == unit)
		return true;
	auto* mt = dynamic_cast<CGroundMoveType*>(owner->moveType);
	if (mt == nullptr || KT1::Core::Builders::Faces(owner->frontdir.x, owner->frontdir.z, unit->pos.x - owner->pos.x, unit->pos.z - owner->pos.z))
		return true;
	mt->KT1FaceBody(unit->pos);
	return false;
}


void CBuilderCAI::ExecuteRepair(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// not all builders are repair-capable by default
	if (!owner->unitDef->canRepair)
		return;

	if (c.GetNumParams() == 1 || c.GetNumParams() == 5) {
		// repair unit
		CUnit* unit = unitHandler.GetUnit(c.GetParam(0));

		if (unit == nullptr) {
			StopMoveAndFinishCommand();
			return;
		}

		if (tempOrder && owner->moveState <= MOVESTATE_MANEUVER) {
			// limit how far away we go when not roaming
			if (LinePointDist(commandPos1, commandPos2, unit->pos) > std::max(500.0f, GetBuildRange(unit->buildeeRadius))) {
				StopMoveAndFinishCommand();
				return;
			}
		}

		if (c.GetNumParams() == 5) {
			const float3& pos = c.GetPos(1);
			const float radius = c.GetParam(4) + 100.0f; // do not walk too far outside repair area

			if ((pos - unit->pos).SqLength2D() > radius * radius ||
				(unit->IsMoving() && ((c.IsInternalOrder() && !TargetInterceptable(unit, unit->speed.Length2D())) || ownerBuilder->curBuild == unit)
				&& !IsInBuildRange(unit))) {
				StopMoveAndFinishCommand();
				return;
			}
		}

		// do not consider units under construction irreparable
		// even if they can be repaired
		bool canRepairUnit = true;
		// KT1 hook (port 10-069): refuelling or a damaged shield keeps the order; an airborne flyer refuses it
		const KT1::Core::Builders::RepairFacts kt1Repair = KT1::Builders::RepairFactsOf(*unit);
		canRepairUnit &= ((unit->beingBuilt) || (unit->unitDef->repairable && KT1::Core::Builders::RepairWanted(kt1Repair)));
		canRepairUnit &= !KT1::Core::Builders::RepairRefused(kt1Repair);
		canRepairUnit &= ((unit != owner) || owner->unitDef->canSelfRepair);
		canRepairUnit &= (!unit->soloBuilder || (unit->soloBuilder == owner));
		canRepairUnit &= (!c.IsInternalOrder() || (c.GetOpts() & CONTROL_KEY) || !CBuilderCaches::IsUnitBeingReclaimed(unit, owner));
		canRepairUnit &= (UpdateTargetLostTimer(unit->id) != 0);
		canRepairUnit &= teamHandler.Ally(owner->allyteam, unit->allyteam);  // KT1 hook: no repair or build assist of a non-ally

		if (canRepairUnit) {
			// KT1 hook: OR9b, a repair does not drive after its target
			const KT1::Core::Builders::WorkStep kt1Step = KT1WorkStep(c, unit, KT1::Core::Builders::WorkOn::Repair, false);
			if (kt1Step == KT1::Core::Builders::WorkStep::End)
				StopMoveAndFinishCommand();
			if (kt1Step != KT1::Core::Builders::WorkStep::Go)
				return;
			// KT1 hook (BP3a): out of reach, the original walks up to the building's edge before it repairs or assists
			// (CUnitRepairTask.cpp:436-471), and measures a guarded factory's product to the factory
			if (ownerBuilder->curBuild != unit) {
				const CUnit* host = static_cast<const CUnit*>(KT1WorkAt(unit, commandQue));
				if (kt1StandUnit != host->id) {
					kt1StandUnit = host->id;
					kt1StandState = 0;
					kt1StandTries = 0;
				}
				if (KT1StandWalk(host->unitDef, host->pos, host->buildFacing, KT1AssistRadius(*owner, *unit, *host, commandQue, range3D), false))
					return;
			}
			if (MoveInBuildRange(unit) && KT1FacesRepair(unit))
				ownerBuilder->SetRepairTarget(unit);
		} else {
			StopMoveAndFinishCommand();
		}
	} else if (c.GetNumParams() == 4) {
		// area repair
		const float3 pos = c.GetPos(0);
		const float radius = c.GetParam(3);

		ownerBuilder->StopBuild();
		if (FindRepairTargetAndRepair(pos, radius, c.GetOpts(), false, (c.GetOpts() & META_KEY))) {
			inCommand = CMD_STOP;
			SlowUpdate();
			return;
		}

		if (!(c.GetOpts() & ALT_KEY))
			StopMoveAndFinishCommand();

	} else {
		StopMoveAndFinishCommand();
	}
}


void CBuilderCAI::ExecuteCapture(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// not all builders are capture-capable by default
	if (!owner->unitDef->canCapture)
		return;

	if (c.GetNumParams() == 1 || c.GetNumParams() == 5) {
		// capture unit
		CUnit* unit = unitHandler.GetUnit(c.GetParam(0));

		// KT1 hook (DS-000106): a target killed before the capture started ends the order, not its later deletion
		if (unit == nullptr || KT1::Core::Cues::CaptureEnds(unit->isDead, ownerBuilder->curCapture == unit)) {
			StopMoveAndFinishCommand();
			return;
		}

		// KT1 hook (DS-000174): a target in the air ends the order, on the way there too
		if (KT1::Core::Builders::CaptureRefused(unit->unitDef->canfly && unit->IsInAir())) {
			ownerBuilder->StopBuild();
			StopMoveAndFinishCommand();
			return;
		}

		if (c.GetNumParams() == 5) {
			const float3& pos = c.GetPos(1);
			const float radius = c.GetParam(4) + 100.0f; // do not walk too far outside capture area

			if (((pos - unit->pos).SqLength2D() > (radius * radius) ||
				(ownerBuilder->curCapture == unit && unit->IsMoving() && !IsInBuildRange(unit)))) {
				StopMoveAndFinishCommand();
				return;
			}
		}

		if (unit->unitDef->capturable && unit->team != owner->team && UpdateTargetLostTimer(unit->id)) {
			// KT1 hook: OR9b, one walk; the target may drive 10 map units off
			const KT1::Core::Builders::WorkStep kt1Step = KT1WorkStep(c, unit, KT1::Core::Builders::WorkOn::Capture, ownerBuilder->curCapture == unit);
			if (kt1Step == KT1::Core::Builders::WorkStep::End) {
				ownerBuilder->StopBuild();
				StopMoveAndFinishCommand();
			}
			if (kt1Step != KT1::Core::Builders::WorkStep::Go)
				return;
			if (MoveInBuildRange(unit)) {
				ownerBuilder->SetCaptureTarget(unit);
			}
		} else {
			StopMoveAndFinishCommand();
		}
	} else if (c.GetNumParams() == 4) {
		// area capture
		const float3 pos = c.GetPos(0);
		const float radius = c.GetParam(3);

		ownerBuilder->StopBuild();

		if (FindCaptureTargetAndCapture(pos, radius, c.GetOpts(), (c.GetOpts() & META_KEY))) {
			inCommand = CMD_STOP;
			SlowUpdate();
			return;
		}

		if (!(c.GetOpts() & ALT_KEY))
			StopMoveAndFinishCommand();

	} else {
		StopMoveAndFinishCommand();
	}
}


void CBuilderCAI::ExecuteGuard(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canGuard)
		return;
	if (KT1Producing()) {   // KT1 hook: SPC-015 R1, it follows; its own work goes on
		CMobileCAI::ExecuteGuard(c);
		return;
	}

	CUnit* guardee = unitHandler.GetUnit(c.GetParam(0));

	if (guardee == nullptr) {
		StopMoveAndFinishCommand();
		return;
	}
	if (guardee == owner) {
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


	if (CBuilder* b = dynamic_cast<CBuilder*>(guardee)) {
		if (b->terraforming) {
			if (MoveInBuildRange(b->terraformCenter, b->terraformRadius * 0.7f)) {
				ownerBuilder->HelpTerraform(b);
			} else {
				StopSlowGuard();
			}
			return;
		} else if (b->curReclaim && !b->curReclaim->detached && owner->unitDef->canReclaim) {
			StopSlowGuard();
			if (!ReclaimObject(b->curReclaim)) {
				StopMove();
			}
			return;
		} else if (b->curResurrect && !b->curResurrect->detached && owner->unitDef->canResurrect) {
			StopSlowGuard();
			if (!ResurrectObject(b->curResurrect)) {
				StopMove();
			}
			return;
		} else {
			ownerBuilder->StopBuild();
		}

		const bool pushRepairCommand =
			(  b->curBuild != nullptr) &&
			(  b->curBuild->soloBuilder == nullptr || b->curBuild->soloBuilder == owner) &&
			(( b->curBuild->beingBuilt && owner->unitDef->canAssist) ||
			( !b->curBuild->beingBuilt && owner->unitDef->canRepair));

		if (pushRepairCommand) {
			StopSlowGuard();

			// Guard-generated repairs must not be copied into a repeating queue.
			Command nc(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, b->curBuild->id);

			commandQue.push_front(nc);
			inCommand = CMD_STOP;
			SlowUpdate();
			return;
		}
	}

	if (CFactory* fac = dynamic_cast<CFactory*>(guardee)) {
		const bool pushRepairCommand =
			(  fac->curBuild != nullptr) &&
			(  fac->curBuild->soloBuilder == nullptr || fac->curBuild->soloBuilder == owner) &&
			(( fac->curBuild->beingBuilt && owner->unitDef->canAssist) ||
			 (!fac->curBuild->beingBuilt && owner->unitDef->canRepair));

		if (pushRepairCommand) {
			StopSlowGuard();

			commandQue.push_front(Command(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, fac->curBuild->id));
			inCommand = CMD_STOP;
			// SlowUpdate();
			return;
		}
	}

	if (!(c.GetOpts() & CONTROL_KEY) && CBuilderCaches::IsUnitBeingReclaimed(guardee, owner))
		return;

	// KT1 hook: IN2, an engineer stands where the orders rule keeps it, within twice its build distance; its repairs come from there too
	if (!guardee->beingBuilt && KT1::Orders::KeepsGuardSpot(KT1::Doors::Now(), owner->id)) {
		StopSlowGuard();
		// but it walks up to a missile, an upgrade or a shield it can help with: that work counts one build distance only
		if (KT1::Orders::WalksToHelp(KT1::Doors::Now(), owner->id, guardee->id)) {
			MoveInBuildRange(guardee->pos, KT1::Core::Reach::Radius(ownerBuilder->buildDistance, owner->unitDef->kt1ReachSide,
				guardee->unitDef->kt1ReachSide, range3D ? owner->pos.y - guardee->pos.y : 0.0f, false));
			return;
		}
		NonMoving();
		return;
	}

	const float3 pos    = guardee->pos;
	const float  radius = (guardee->immobile) ? guardee->buildeeRadius : guardee->buildeeRadius * 0.8f; // in case of mobile units reduce radius a bit

	if (MoveInBuildRange(pos, radius)) {
		StartSlowGuard(guardee->moveType->GetMaxSpeed());

		const bool pushRepairCommand =
			(  guardee->health < guardee->maxHealth) &&
			(  guardee->beingBuilt || KT1::Core::Orders::StandsStill(guardee->speed.x, guardee->speed.z)) &&   // KT1 hook: BP3a, none while it drives
			(  guardee->soloBuilder == nullptr || guardee->soloBuilder == owner) &&
			(( guardee->beingBuilt && owner->unitDef->canAssist) ||
			 (!guardee->beingBuilt && owner->unitDef->canRepair));

		if (pushRepairCommand) {
			StopSlowGuard();

			// KT1 ORD-005: this is a guard subcommand, like assisting curBuild above.
			// Leave the actual guard visible to OrderIndex and out of repeat copies.
			commandQue.push_front(Command(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, guardee->id));
			inCommand = CMD_STOP;
			return;
		}

		NonMoving();
	} else {
		StopSlowGuard();
	}
}


void CBuilderCAI::ExecuteReclaim(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// not all builders are reclaim-capable by default
	if (!owner->unitDef->canReclaim)
		return;

	if (c.GetNumParams() == 1 || c.GetNumParams() == 5) {
		const int signedId = (int) c.GetParam(0);

		if (signedId < 0) {
			LOG_L(L_WARNING, "Trying to reclaim unit or feature with id < 0 (%i), aborting.", signedId);
			return;
		}

		const unsigned int uid = signedId;

		const bool checkForBetterTarget = ((++randomCounter % 5) == 0);
		if (checkForBetterTarget && c.IsInternalOrder() && (c.GetNumParams() >= 5)) {
			// regular check if there is a closer reclaim target
			CSolidObject* obj;

			if (uid >= unitHandler.MaxUnits()) {
				obj = featureHandler.GetFeature(uid - unitHandler.MaxUnits());
			} else {
				obj = unitHandler.GetUnit(uid);
			}

			if (obj) {
				const float3& pos = c.GetPos(1);
				const float radius = c.GetParam(4);
				const float curdist = pos.SqDistance2D(obj->pos);

				const bool recUnits = !!(c.GetOpts() & META_KEY);
				const bool recEnemyOnly = (c.GetOpts() & META_KEY) && (c.GetOpts() & CONTROL_KEY);
				const bool recSpecial = !!(c.GetOpts() & CONTROL_KEY);

				ReclaimOption recopt = REC_NORESCHECK;
				if (recUnits)     recopt |= REC_UNITS;
				if (recEnemyOnly) recopt |= REC_ENEMYONLY;
				if (recSpecial)   recopt |= REC_SPECIAL;

				const int rid = FindReclaimTarget(pos, radius, c.GetOpts(), recopt, curdist);
				if ((rid > 0) && (rid != uid)) {
					StopMoveAndFinishCommand();
					CBuilderCaches::RemoveUnitFromReclaimers(owner);
					CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
					return;
				}
			}
		}

		if (uid >= unitHandler.MaxUnits()) { // reclaim feature
			CFeature* feature = featureHandler.GetFeature(uid - unitHandler.MaxUnits());

			if (feature != nullptr) {
				bool featureBeingResurrected = CBuilderCaches::IsFeatureBeingResurrected(feature->id, owner);
				featureBeingResurrected &= c.IsInternalOrder();

				if (featureBeingResurrected || !ReclaimObject(feature)) {
					StopMoveAndFinishCommand();
					CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
				} else {
					CBuilderCaches::AddUnitToFeatureReclaimers(owner);
				}
			} else {
				StopMoveAndFinishCommand();
				CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
			}

			CBuilderCaches::RemoveUnitFromReclaimers(owner);
		} else { // reclaim unit
			CUnit* unit = unitHandler.GetUnit(uid);

			if (unit != nullptr && c.GetNumParams() == 5) {
				const float3& pos = c.GetPos(1);
				const float radius = c.GetParam(4) + 100.0f; // do not walk too far outside reclaim area

				const bool outOfReclaimRange =
					(pos.SqDistance2D(unit->pos) > radius * radius) ||
					(ownerBuilder->curReclaim == unit && unit->IsMoving() && !IsInBuildRange(unit));
				const bool busyAlliedBuilder =
					unit->unitDef->builder &&
					!unit->commandAI->commandQue.empty() &&
					teamHandler.Ally(owner->allyteam, unit->allyteam);

				if (outOfReclaimRange || busyAlliedBuilder) {
					StopMoveAndFinishCommand();
					CBuilderCaches::RemoveUnitFromReclaimers(owner);
					CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
					return;
				}
			}

			if (unit != nullptr && unit != owner && unit->isReclaimable && UpdateTargetLostTimer(unit->id) && unit->AllowedReclaim(owner)) {
				// KT1 hook: OR9b, a unit that has driven out of reach is let go
				const KT1::Core::Builders::WorkStep kt1Step = KT1WorkStep(c, unit, KT1::Core::Builders::WorkOn::Reclaim, false);
				if (kt1Step == KT1::Core::Builders::WorkStep::End) {
					CBuilderCaches::RemoveUnitFromReclaimers(owner);
					ownerBuilder->StopBuild();
					StopMoveAndFinishCommand();
				} else if (kt1Step == KT1::Core::Builders::WorkStep::Keep) {
					CBuilderCaches::AddUnitToReclaimers(owner);
				} else if (!ReclaimObject(unit)) {
					StopMoveAndFinishCommand();
				} else {
					CBuilderCaches::AddUnitToReclaimers(owner);
				}
			} else {
				CBuilderCaches::RemoveUnitFromReclaimers(owner);
				StopMoveAndFinishCommand();
			}

			CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
		}
	} else if (c.GetNumParams() == 4) {
		// area reclaim
		const float3 pos = c.GetPos(0);
		const float radius = c.GetParam(3);
		const bool recUnits = !!(c.GetOpts() & META_KEY);
		const bool recEnemyOnly = (c.GetOpts() & META_KEY) && (c.GetOpts() & CONTROL_KEY);
		const bool recSpecial = !!(c.GetOpts() & CONTROL_KEY);

		CBuilderCaches::RemoveUnitFromReclaimers(owner);
		CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
		ownerBuilder->StopBuild();

		ReclaimOption recopt = REC_NORESCHECK;
		if (recUnits)     recopt |= REC_UNITS;
		if (recEnemyOnly) recopt |= REC_ENEMYONLY;
		if (recSpecial)   recopt |= REC_SPECIAL;

		if (FindReclaimTargetAndReclaim(pos, radius, c.GetOpts(), recopt)) {
			inCommand = CMD_STOP;
			SlowUpdate();
			return;
		}

		if (!(c.GetOpts() & ALT_KEY))
			StopMoveAndFinishCommand();

	} else {
		// wrong number of parameters
		CBuilderCaches::RemoveUnitFromReclaimers(owner);
		CBuilderCaches::RemoveUnitFromFeatureReclaimers(owner);
		StopMoveAndFinishCommand();
	}
}


bool CBuilderCAI::ResurrectObject(CFeature *feature) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (MoveInBuildRange(feature, true)) {
		ownerBuilder->SetResurrectTarget(feature);
		return true;
	}

	return (owner->moveType->progressState != AMoveType::Failed);
}


void CBuilderCAI::ExecuteResurrect(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// not all builders are resurrect-capable by default
	if (!owner->unitDef->canResurrect)
		return;

	if (c.GetNumParams() == 1 || c.GetNumParams() == 5) {
		const unsigned int id = (unsigned int) c.GetParam(0);

		if (id >= unitHandler.MaxUnits()) { // resurrect feature
			CFeature* feature = featureHandler.GetFeature(id - unitHandler.MaxUnits());

			if (feature && feature->udef != nullptr) {
				if ((c.IsInternalOrder() && !(c.GetOpts() & CONTROL_KEY) && CBuilderCaches::IsFeatureBeingReclaimed(feature->id, owner)) ||
					!ResurrectObject(feature)) {
					CBuilderCaches::RemoveUnitFromResurrecters(owner);
					StopMoveAndFinishCommand();
				}
				else {
					CBuilderCaches::AddUnitToResurrecters(owner);
				}
			} else {
				CBuilderCaches::RemoveUnitFromResurrecters(owner);

				if (ownerBuilder->lastResurrected && unitHandler.GetUnitUnsafe(ownerBuilder->lastResurrected) != nullptr && owner->unitDef->canRepair) {
					// resurrection finished, start repair (by overwriting the current order)
					const uint32_t works = c.GetKT1Works(); // KT1 hook DS-000042
					if (c.GetNumParams() == 5) {
						float3 pos = c.GetPos(1);
						float radius = c.GetParam(4);
						c = Command(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, ownerBuilder->lastResurrected, pos);
						c.PushParam(radius);
					} else {
						c = Command(CMD_REPAIR, c.GetOpts() | INTERNAL_ORDER, ownerBuilder->lastResurrected);
					}
					c.SetKT1Works(works);
					ownerBuilder->lastResurrected = 0;
					inCommand = CMD_STOP;
					SlowUpdate();
					return;
				}

				StopMoveAndFinishCommand();
			}
		} else { // resurrect unit
			CBuilderCaches::RemoveUnitFromResurrecters(owner);
			StopMoveAndFinishCommand();
		}
	} else if (c.GetNumParams() == 4) {
		// area resurrect
		const float3 pos = c.GetPos(0);
		const float radius = c.GetParam(3);

		if (FindResurrectableFeatureAndResurrect(pos, radius, c.GetOpts(), (c.GetOpts() & META_KEY))) {
			inCommand = CMD_STOP;
			SlowUpdate();
			return;
		}

		if (!(c.GetOpts() & ALT_KEY))
			StopMoveAndFinishCommand();

	} else {
		// wrong number of parameters
		CBuilderCaches::RemoveUnitFromResurrecters(owner);
		StopMoveAndFinishCommand();
	}
}


void CBuilderCAI::ExecutePatrol(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canPatrol)
		return;

	if (c.GetNumParams() < 3)
		return;
	if (KT1PatrolHold(owner, commandQue))   // KT1 hook: DS-000245
		return;
	if (owner->moveType->PatrolLegWaits())   // KT1 hook: M27P
		return;

	Command temp(CMD_FIGHT, c.GetOpts() | INTERNAL_ORDER, c.GetPos(0));
	temp.SetKT1Works(c.GetTag()); // KT1 hook DS-000042: the drive to this point, which goes to the queue's end

	commandQue.push_back(c);
	commandQue.back().SetTag(c.GetTag()); // KT1 hook: 11-024 a rotated patrol point keeps its tag (its age)
	commandQue.pop_front();
	commandQue.push_front(temp);
	Command tmpC(CMD_PATROL);
	eoh->CommandFinished(*owner, tmpC);
	SlowUpdate();
}


void CBuilderCAI::ExecuteFight(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(c.IsInternalOrder() || owner->unitDef->canFight);
	if (KT1Producing()) {   // KT1 hook: SPC-015 R1, no repair or reclaim on the way: its own work goes on
		CMobileCAI::ExecuteFight(c);
		return;
	}
	if (KT1PatrolHold(owner, commandQue))   // KT1 hook: DS-000245
		return;

	if (tempOrder) {
		tempOrder = false;
		inCommand = CMD_FIGHT;
	}
	if (c.GetNumParams() < 3) {
		LOG_L(L_ERROR, "[BuilderCAI::%s][f=%d][id=%d][#c.params=%d min=3]", __func__, gs->frameNum, owner->id, c.GetNumParams());
		return;
	}

	if (c.GetNumParams() >= 6) {
		if (inCommand == CMD_STOP)
			commandPos1 = c.GetPos(3);

	} else {
		// Some hackery to make sure the line (commandPos1,commandPos2) is NOT
		// rotated (only shortened) if we reach this because the previous return
		// fight command finished by the 'if((curPos-pos).SqLength2D()<(64*64)){'
		// condition, but is actually updated correctly if you click somewhere
		// outside the area close to the line (for a new command).
		if (f3SqDist(owner->pos, commandPos1 = ClosestPointOnLine(commandPos1, commandPos2, owner->pos)) > Square(96.0f))
			commandPos1 = owner->pos;
	}

	float3 pos = c.GetPos(0);
	if (inCommand == CMD_STOP) {
		inCommand = CMD_FIGHT;
		commandPos2 = pos;
	}

	float3 curPosOnLine = ClosestPointOnLine(commandPos1, commandPos2, owner->pos);

	if (c.GetNumParams() >= 6)
		pos = curPosOnLine;

	if (pos != owner->moveType->goalPos)
		SetGoal(pos, owner->pos);

	const UnitDef* ownerDef = owner->unitDef;

	const bool resurrectMode = !!(c.GetOpts() & ALT_KEY);
	const bool reclaimEnemyMode = !!(c.GetOpts() & META_KEY);
	const bool reclaimEnemyOnlyMode = (c.GetOpts() & CONTROL_KEY) && (c.GetOpts() & META_KEY);

	ReclaimOption recopt;
	if (resurrectMode       ) recopt |= REC_NONREZ;
	if (reclaimEnemyMode    ) recopt |= REC_ENEMY;
	if (reclaimEnemyOnlyMode) recopt |= REC_ENEMYONLY;

	const float searchRadius = (owner->immobile ? 0.0f : (300.0f * owner->moveState)) + ownerBuilder->buildDistance;

	// KT1 hook: ORD-004 v6 R3, R5, a patrolling builder's repair and reclaim come from system Orders (Core/Orders
	// PatrolBuild, with the store gates), not from this search
	const bool kt1Patrol = KT1::Orders::PatrolGoesOn(KT1::Doors::Now()) && KT1OnPatrol(commandQue);

	// Priority 1: Repair
	if (!kt1Patrol && !kt1PauseLifted && !reclaimEnemyOnlyMode && (ownerDef->canRepair || ownerDef->canAssist) && FindRepairTargetAndRepair(curPosOnLine, searchRadius, c.GetOpts(), true, resurrectMode)){
		tempOrder = true;
		inCommand = CMD_STOP;

		if (lastPC1 != gs->frameNum) {  //avoid infinite loops
			lastPC1 = gs->frameNum;
			SlowUpdate();
		}

		return;
	}

	// Priority 2: Resurrect (optional)
	if (!kt1Patrol && !kt1PauseLifted && !reclaimEnemyOnlyMode && resurrectMode && ownerDef->canResurrect && FindResurrectableFeatureAndResurrect(curPosOnLine, searchRadius, c.GetOpts(), false)) {
		tempOrder = true;
		inCommand = CMD_STOP;

		if (lastPC2 != gs->frameNum) {  //avoid infinite loops
			lastPC2 = gs->frameNum;
			SlowUpdate();
		}

		return;
	}

	// Priority 3: Reclaim / reclaim non resurrectable (optional) / reclaim enemy units (optional)
	if (!kt1Patrol && !kt1PauseLifted && ownerDef->canReclaim && FindReclaimTargetAndReclaim(curPosOnLine, searchRadius, c.GetOpts(), recopt)) {
		tempOrder = true;
		inCommand = CMD_STOP;

		if (lastPC3 != gs->frameNum) {  //avoid infinite loops
			lastPC3 = gs->frameNum;
			SlowUpdate();
		}

		return;
	}

	// ORD-004 v7 R12, R14 (as CMobileCAI::ExecuteFight, pin 5987fc27b3): a patrolling unit standing after a fight within reach of
	// the point it was approaching goes straight on to the next point; builder-CAI units (the tanks of ORD-004-T among them) did
	// this only through the stock 64-elmo end, which the exact leg arrival below replaced (L17262)
	if (kt1Patrol && c.IsInternalOrder() && owner->lastFireWeapon > 0 && gs->frameNum - owner->lastFireWeapon <= 2 * GAME_SPEED
			&& owner->speed.SqLength2D() < KT1::Core::PerStep::SpeedSq(0.01f, GAME_SPEED) && owner->pos.SqDistance2D(c.GetPos(0)) <= Square(owner->maxRange)) {
		StopMoveAndFinishCommand();
		return;
	}
	// KT1 hook: ORD-004 (owner play-test 2026-12-09): a patrolling builder reaches each patrol point as a move order does (the
	// move type's arrival, as CMobileCAI's patrol), not 64 elmos short: at the game's scale that is 8 map units, and the commander
	// turned off for the next point before every point and never reached one
	// a leg in which the unit fought keeps the stock end (straight on toward the next point after the fight, ORD-004-T)
	// the leg is its point, not the command tag: an engagement re-queues the patrol command with a new tag (L17217)
	if (kt1Patrol && c.GetNumParams() < 6 && c.GetPos(0) != kt1LegGoal) {
		kt1LegGoal = c.GetPos(0);
		kt1LegStart = gs->frameNum;
	}
	bool kt1LegFought = false;
	for (const CWeapon* w: owner->weapons) {
		if (w->reloadStatus - KT1::Core::UnitScript::LiveReload(w->reloadTime, owner->reloadSpeed, GAME_SPEED) >= kt1LegStart)
			kt1LegFought = true;
	}
	if (kt1Patrol && c.GetNumParams() < 6 && !kt1LegFought && !owner->HaveTarget()) {
		// the leg ends at the point itself (the move type's own goal radius, at least one square): the move order's extended
		// arrival with more points queued let the commander turn off 3 to 5 map units short (L17176)
		const AMoveType* mt = owner->moveType;
		const float arrive = std::max(mt->GetGoalRadius(0.0f), float(SQUARE_SIZE));
		if (mt->progressState == AMoveType::Failed) {
			StopMoveAndFinishCommand();
			return;
		}
		// ORD-004 v12 R6 (CG-17): a move type Done at a work spot (a reclaim or repair off the leg) is not the leg's arrival; only a
		// stop with the leg's point as the goal is, else the builder turned back for the next point after each job off the route
		const bool doneHere = mt->progressState == AMoveType::Done && owner->speed.SqLength2D() < 1e-4f &&
		                      mt->goalPos.SqDistance2D(pos) <= Square(arrive + SQUARE_SIZE);
		if (owner->pos.SqDistance2D(pos) <= Square(arrive) || doneHere) {
			kt1LegGoal = -OnesVector;
			FinishCommand();
			return;
		}
		if (!mt->IsMovingTowards(pos, mt->GetGoalRadius(0.0f), false))
			SetGoal(pos, owner->pos);
		return;
	}

	if (f3SqDist(owner->pos, pos) < Square(64.0f)) {
		StopMoveAndFinishCommand();
		return;
	}

	if (owner->HaveTarget() && owner->moveType->progressState != AMoveType::Done) {
		StopMove();
	} else {
		SetGoal(owner->moveType->goalPos, owner->pos);
	}
}


void CBuilderCAI::ExecuteRestore(Command& c)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!owner->unitDef->canRestore)
		return;

	if (inCommand == CMD_RESTORE) {
		if (!ownerBuilder->terraforming)
			StopMoveAndFinishCommand();

		return;
	}

	if (owner->unitDef->canRestore) {
		const float3 pos(c.GetParam(0), CGround::GetHeightReal(c.GetParam(0), c.GetParam(2)), c.GetParam(2));
		const float radius = std::min(c.GetParam(3), 200.0f);

		if (MoveInBuildRange(pos, radius * 0.7f)) {
			ownerBuilder->StartRestore(pos, radius);
			inCommand = CMD_RESTORE;
		}
	}
}


int CBuilderCAI::GetDefaultCmd(const CUnit* pointed, const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (pointed != nullptr) {
		if (!teamHandler.Ally(gu->myAllyTeam, pointed->allyteam)) {
			if (owner->unitDef->canAttack && (owner->maxRange > 0.0f))
				return CMD_ATTACK;

			// KT1 hook (DS-000109): a finished, capturable enemy takes Capture before Reclaim
			if (KT1::Core::Input::RightClickCapture(owner->unitDef->canCapture, pointed->unitDef->capturable,
					KT1::Doors::ParamOf(*pointed, "eco_capturable", 1) == 0, pointed->beingBuilt))
				return CMD_CAPTURE;

			if (owner->unitDef->canReclaim && pointed->isReclaimable)
				return CMD_RECLAIM;
		} else {
			// KT1 hook (PARITY:OR1e): guard a damaged unit, not repair it; the order stays
			const auto& params = pointed->unitDef->customParams;
			const auto plant = params.find("plant");
			switch (KT1::Core::Input::RightClickFriend({pointed->beingBuilt, !pointed->unitDef->IsImmobileUnit(),
					(plant != params.end() && plant->second == "1") || params.find("spc_silo_kind") != params.end(),
					ownerBuilder->CanAssistUnit(pointed), ownerBuilder->CanRepairUnit(pointed), pointed->CanTransport(owner), owner->unitDef->canGuard})) {
				case KT1::Core::Input::FriendClick::Repair: return CMD_REPAIR;
				case KT1::Core::Input::FriendClick::Load: return CMD_LOAD_ONTO;
				case KT1::Core::Input::FriendClick::Guard: return CMD_GUARD;
				case KT1::Core::Input::FriendClick::None: break;
			}
		}
	}

	if (feature != nullptr) {
		if (owner->unitDef->canResurrect && feature->udef != nullptr)
			return CMD_RESURRECT;

		if (owner->unitDef->canReclaim && feature->isReclaimable)
			return CMD_RECLAIM;
	}

	return CMD_MOVE;
}


bool CBuilderCAI::ReclaimObject(CSolidObject* object) {
	RECOIL_DETAILED_TRACY_ZONE;
	// KT1 hook: a guard reclaims without a reclaim order of its own in front
	const unsigned int tag = commandQue.empty() ? 0 : commandQue.front().GetTag();
	const bool walkEnded = tag != 0 && kt1WorkTag == tag && owner->moveType->progressState != AMoveType::Active;
	const float reach = KT1ReclaimRadius(*ownerBuilder, *object, commandQue, range3D, walkEnded || ownerBuilder->curReclaim == object);
	const float stand = GetBuildRange(KT1ReclaimRadius(*ownerBuilder, *object, commandQue, range3D, false));
	if (MoveInBuildRange(object->pos, reach, false, stand)) {
		ownerBuilder->SetReclaimTarget(object);
		return true;
	}
	kt1WorkTag = tag;   // the walk of this order is on its way

	return (owner->moveType->progressState != AMoveType::Failed);
}


int CBuilderCAI::FindReclaimTarget(const float3& pos, float radius, unsigned char cmdopt, ReclaimOption recoptions, float bestStartDist) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	const bool noResCheck   = recoptions & REC_NORESCHECK;
	const bool recUnits     = recoptions & REC_UNITS;
	const bool recNonRez    = recoptions & REC_NONREZ;
	const bool recEnemy     = recoptions & REC_ENEMY;
	const bool recEnemyOnly = recoptions & REC_ENEMYONLY;
	const bool recSpecial   = recoptions & REC_SPECIAL;

	const CSolidObject* best = nullptr;
	float bestDist = bestStartDist;
	bool stationary = false;
	int rid = -1;

	if (recUnits || recEnemy || recEnemyOnly) {
		QuadFieldQuery qfQuery;
		quadField.GetUnitsExact(qfQuery, pos, radius, false);

		for (const CUnit* u: *qfQuery.units) {
			if (u == owner)
				continue;
			if (!u->isReclaimable)
				continue;
			if (!((!recEnemy && !recEnemyOnly) || !teamHandler.Ally(owner->allyteam, u->allyteam)))
				continue;
			if (!(u->losStatus[owner->allyteam] & (LOS_INRADAR|LOS_INLOS)))
				continue;

			// reclaim stationary targets first
			if (u->IsMoving() && stationary)
				continue;

			// do not reclaim friendly builders that are busy
			if (u->unitDef->builder && teamHandler.Ally(owner->allyteam, u->allyteam) && !u->commandAI->commandQue.empty())
				continue;

			const float dist = f3SqDist(u->pos, owner->pos);
			if (dist < bestDist || (!stationary && !u->IsMoving())) {
				if (owner->immobile && !IsInBuildRange(u))
					continue;

				if (!stationary && !u->IsMoving())
					stationary = true;

				bestDist = dist;
				best = u;
			}
		}
		if (best != nullptr)
			rid = best->id;
	}

	if ((!best || !stationary) && !recEnemyOnly) {
		best = nullptr;
		const CTeam* team = teamHandler.Team(owner->team);
		QuadFieldQuery qfQuery;
		quadField.GetFeaturesExact(qfQuery, pos, radius, false);
		bool metal = false;

		for (const CFeature* f: *qfQuery.features) {
			if (!f->isReclaimable)
				continue;
			if (!recSpecial && !f->def->autoreclaim)
				continue;

			if (recNonRez && f->udef != nullptr)
				continue;

			if (recSpecial && metal && f->defResources.metal <= 0.0)
				continue;

			const float dist = f3SqDist(f->pos, owner->pos);

			if ((dist < bestDist || (recSpecial && !metal && f->defResources.metal > 0.0)) &&
				(noResCheck ||
				((f->defResources.metal  > 0.0f) && (team->res.metal  < team->resStorage.metal)) ||
				((f->defResources.energy > 0.0f) && (team->res.energy < team->resStorage.energy)))
			) {
				if (!f->IsInLosForAllyTeam(owner->allyteam))
					continue;

				if (!owner->unitDef->canmove && !IsInBuildRange(f))
					continue;

				if (CBuilderCaches::IsFeatureBeingResurrected(f->id, owner))
					continue;

				metal |= (recSpecial && !metal && f->defResources.metal > 0.0f);

				bestDist = dist;
				best = f;
			}
		}

		if (best != nullptr)
			rid = unitHandler.MaxUnits() + best->id;
	}

	return rid;
}


/******************************************************************************/
//
//  Area searches
//

bool CBuilderCAI::FindReclaimTargetAndReclaim(const float3& pos, float radius, unsigned char cmdopt, ReclaimOption recoptions)
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int rid = FindReclaimTarget(pos, radius, cmdopt, recoptions);

	if (rid < 0)
		return false;

	// FIGHT commands always resource check
	if (!(recoptions & REC_NORESCHECK))
		PushOrUpdateReturnFight();

	Command c(CMD_RECLAIM, cmdopt | INTERNAL_ORDER, rid, pos);
	c.PushParam(radius);
	commandQue.push_front(c);
	return true;
}


bool CBuilderCAI::FindResurrectableFeatureAndResurrect(
	const float3& pos,
	float radius,
	unsigned char options,
	bool freshOnly
) {
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	quadField.GetFeaturesExact(qfQuery, pos, radius, false);

	const CFeature* best = nullptr;
	float bestDist = 1.0e30f;

	for (const CFeature* f: *qfQuery.features) {
		if (f->udef == nullptr)
			continue;

		if (!f->IsInLosForAllyTeam(owner->allyteam))
			continue;

		if (freshOnly && f->reclaimLeft < 1.0f)
			continue;

		const float dist = f3SqDist(f->pos, owner->pos);
		if (dist < bestDist) {
			// dont lock-on to units outside of our reach (for immobile builders)
			if (owner->immobile && !IsInBuildRange(f))
				continue;

			if (!(options & CONTROL_KEY) && CBuilderCaches::IsFeatureBeingReclaimed(f->id, owner))
				continue;

			bestDist = dist;
			best = f;
		}
	}

	if (best != nullptr) {
		Command c(CMD_RESURRECT, options | INTERNAL_ORDER, unitHandler.MaxUnits() + best->id, pos);
		c.PushParam(radius);
		commandQue.push_front(c);
		return true;
	}

	return false;
}


bool CBuilderCAI::FindCaptureTargetAndCapture(
	const float3& pos,
	float radius,
	unsigned char options,
	bool healthyOnly
) {
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	quadField.GetUnitsExact(qfQuery, pos, radius, false);

	const CUnit* best = nullptr;
	float bestDist = 1.0e30f;
	bool stationary = false;

	const bool ctrlOpt = (options & CONTROL_KEY);

	for (const CUnit* unit: *qfQuery.units) {
		const bool isAlliedUnit = teamHandler.Ally(owner->allyteam, unit->allyteam);
		const bool isVisibleUnit = (unit->losStatus[owner->allyteam] & (LOS_INRADAR | LOS_INLOS));
		const bool isCapturableUnit = !unit->beingBuilt && unit->unitDef->capturable
			&& !KT1::Core::Builders::CaptureRefused(unit->unitDef->canfly && unit->IsInAir());   // KT1 hook (DS-000174)

		const bool isEnemyTarget = ((ctrlOpt && owner->team != unit->team) || !isAlliedUnit);
		const bool isValidTarget = ((unit != owner) && isVisibleUnit && isCapturableUnit);

		if (isEnemyTarget && isValidTarget) {
			// capture stationary targets first
			if (unit->IsMoving() && stationary)
				continue;

			if (healthyOnly && unit->health < unit->maxHealth && unit->captureProgress <= 0.0f)
				continue;

			const float dist = f3SqDist(unit->pos, owner->pos);

			if (dist < bestDist || (!stationary && !unit->IsMoving())) {
				if (!owner->unitDef->canmove && !IsInBuildRange(unit))
					continue;

				stationary |= (!stationary && !unit->IsMoving());

				bestDist = dist;
				best = unit;
			}
		}
	}

	if (best != nullptr) {
		commandQue.push_front(Command(CMD_CAPTURE, options | INTERNAL_ORDER, best->id));
		return true;
	}

	return false;
}


bool CBuilderCAI::FindRepairTargetAndRepair(
	const float3& pos,
	float radius,
	unsigned char options,
	bool attackEnemy,
	bool builtOnly
) {
	RECOIL_DETAILED_TRACY_ZONE;
	QuadFieldQuery qfQuery;
	quadField.GetUnitsExact(qfQuery, pos, radius, false);
	const CUnit* bestUnit = nullptr;

	const float maxSpeed = owner->moveType->GetMaxSpeed();
	float unitSpeed = 0.0f;
	float bestDist = 1.0e30f;

	bool haveEnemy = false;
	bool trySelfRepair = false;
	bool stationary = false;

	for (const CUnit* unit: *qfQuery.units) {
		if (teamHandler.Ally(owner->allyteam, unit->allyteam)) {
			if (!haveEnemy && (unit->health < unit->maxHealth)) {
				// don't help allies build unless set on roam
				if (unit->beingBuilt && owner->team != unit->team && (owner->moveState != MOVESTATE_ROAM))
					continue;

				// don't help factories produce units when set on hold pos
				if (unit->beingBuilt && unit->moveDef != nullptr && (owner->moveState == MOVESTATE_HOLDPOS))
					continue;

				// don't assist or repair if can't assist or repair
				if (!ownerBuilder->CanAssistUnit(unit) && !ownerBuilder->CanRepairUnit(unit))
					continue;

				if (unit == owner) {
					trySelfRepair = true;
					continue;
				}
				// repair stationary targets first
				if (unit->IsMoving() && stationary)
					continue;

				if (builtOnly && unit->beingBuilt)
					continue;

				float dist = f3SqDist(unit->pos, owner->pos);

				// avoid targets that are faster than our max speed
				if (unit->IsMoving()) {
					unitSpeed = unit->speed.Length2D();
					dist *= (1.0f + std::max(unitSpeed - maxSpeed, 0.0f));
				}
				if (dist < bestDist || (!stationary && !unit->IsMoving())) {
					// dont lock-on to units outside of our reach (for immobile builders)
					if ((owner->immobile || (unit->IsMoving() && !TargetInterceptable(unit, unitSpeed))) && !IsInBuildRange(unit))
						continue;

					// don't repair stuff that's being reclaimed
					if (!(options & CONTROL_KEY) && CBuilderCaches::IsUnitBeingReclaimed(unit, owner))
						continue;

					stationary |= (!stationary && !unit->IsMoving());

					bestDist = dist;
					bestUnit = unit;
				}
			}
		} else {
			if (unit->IsNeutral())
				continue;

			if (!attackEnemy || !owner->unitDef->canAttack || (owner->maxRange <= 0) )
				continue;

			if (!(unit->losStatus[owner->allyteam] & (LOS_INRADAR | LOS_INLOS)))
				continue;

			const float dist = f3SqDist(unit->pos, owner->pos);

			if ((dist < bestDist) || !haveEnemy) {
				if (owner->immobile && ((dist - unit->buildeeRadius) > owner->maxRange))
					continue;

				bestUnit = unit;
				bestDist = dist;
				haveEnemy = true;
			}
		}
	}

	if (bestUnit == nullptr) {
		if (!trySelfRepair || !owner->unitDef->canSelfRepair || (owner->health >= owner->maxHealth))
			return false;

		bestUnit = owner;
	}

	if (!haveEnemy) {
		if (attackEnemy)
			PushOrUpdateReturnFight();

		Command c(CMD_REPAIR, options | INTERNAL_ORDER, bestUnit->id, pos);
		c.PushParam(radius);
		commandQue.push_front(c);
	} else {
		PushOrUpdateReturnFight(); // attackEnemy must be true
		commandQue.push_front(Command(CMD_ATTACK, options | INTERNAL_ORDER, bestUnit->id));
	}

	return true;
}



void CBuilderCAI::BuggerOff(const float3& pos, float radius) {
	RECOIL_DETAILED_TRACY_ZONE;
	if (owner->unitDef->IsStaticBuilderUnit())
		return;

	CMobileCAI::BuggerOff(pos, radius);
}
