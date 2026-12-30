/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Rules/Tiers/KT1Tiers.h" // KT1 hook: Tiers
#include <cassert>

#include "UnitHandler.h"
#include "SupComUnitStatic.h"
#include "SupComUnitPass.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h" // supcom
#include "Sim/MoveTypes/SupComHalfRate.h" // supcom: Forget
#include "Unit.h"
#include "UnitDefHandler.h"
#include "UnitMemPool.h"
#include "UnitTypes/Builder.h"
#include "UnitTypes/ExtractorBuilding.h"
#include "UnitTypes/Factory.h"

#include "CommandAI/BuilderCAI.h"
#include "Sim/Ecs/Registry.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/ModInfo.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Game/KT1/Host/PosePause.h" // KT1 hook: earlier poses only for units in the picture
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: kt1steplight
#include "Lua/LuaGaia.h"
#include "Lua/LuaRules.h"
#include "Game/KT1/Host/StepCosts.h" // KT1 hook: opt-in wall times
#include "Game/KT1/Rules/UnitScript/GroundStance.h" // KT1 hook: feet on uneven ground
#include "Game/KT1/Rules/Common/MusterGate.h" // KT1 hook: who may carry a deck
#include "Sim/MoveTypes/Systems/GeneralMoveSystem.h"
#include "Sim/MoveTypes/Systems/GroundMoveSystem.h"
#include "Sim/MoveTypes/Systems/UnitTrapCheckSystem.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Weapons/Weapon.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"
#include "System/creg/STL_Deque.h"
#include "System/creg/STL_Set.h"
#include "Sim/Path/HAPFS/PathGlobal.h"

#include "System/Misc/TracyDefs.h"

#include "System/Config/ConfigHandler.h"
CONFIG(bool, UpdateWeaponVectorsMT).deprecated(true);
CONFIG(bool, UpdateBoundingVolumeMT).deprecated(true);


CR_BIND(CUnitHandler, )
CR_REG_METADATA(CUnitHandler, (
	CR_MEMBER(idPool),

	CR_MEMBER(units),
	CR_MEMBER(unitsByDefs),
	CR_MEMBER(activeUnits),
	CR_MEMBER(deckUnits),
	CR_MEMBER(unitsToBeRemoved),

	CR_MEMBER(builderCAIs),

	CR_MEMBER(activeSlowUpdateUnit),
	CR_MEMBER(activeUpdateUnit),

	CR_MEMBER(maxUnits),
	CR_MEMBER(maxUnitRadius),

	CR_MEMBER(inUpdateCall)
))



UnitMemPool unitMemPool;

CUnitHandler unitHandler;


CUnit* CUnitHandler::NewUnit(const UnitDef* ud)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// special static builder structures that can always be given
	// move orders (which are passed on to all mobile buildees)
	if (ud->IsFactoryUnit())
		return (unitMemPool.alloc<CFactory>());

	if (ud->IsMobileBuilderUnit() || ud->IsStaticBuilderUnit())
		return (unitMemPool.alloc<CBuilder>());

	if (ud->IsBuildingUnit() && ud->IsExtractorUnit())
		return (unitMemPool.alloc<CExtractorBuilding>());

	return (unitMemPool.alloc<CUnit>());
}



void CUnitHandler::Init() {
	RECOIL_DETAILED_TRACY_ZONE;
	GroundMoveSystem::Init();
	GeneralMoveSystem::Init();
	UnitTrapCheckSystem::Init();

	{
		// set the global (runtime-constant) unit-limit as the sum
		// of  all team unit-limits, which is *always* <= MAX_UNITS
		// (note that this also counts the Gaia team)
		//
		// teams can not be created at runtime, but they can die and
		// in that case the per-team limit is recalculated for every
		// other team in the respective allyteam
		maxUnits = CalcMaxUnits();
		maxUnitRadius = 0.0f;
	}
	{
		activeSlowUpdateUnit = 0;
		activeUpdateUnit = 0;
	}
	{
		units.resize(maxUnits, nullptr);
		activeUnits.reserve(maxUnits);

		unitMemPool.reserve(128);

		// id's are used as indices, so they must lie in [0, units.size() - 1]
		// (furthermore all id's are treated equally, none have special status)
		idPool.Clear();
		idPool.Expand(0, MAX_UNITS);

		for (int teamNum = 0; teamNum < teamHandler.ActiveTeams(); teamNum++) {
			unitsByDefs[teamNum].resize(unitDefHandler->NumUnitDefs() + 1);
		}
	}
}


void CUnitHandler::Kill()
{
	RECOIL_DETAILED_TRACY_ZONE;
	for (CUnit* u: activeUnits) {
		// ~CUnit dereferences featureHandler which is destroyed already
		u->KilledScriptFinished(-1);
		unitMemPool.free(u);
	}
	{
		// do not clear in ctor because creg-loaded objects would be wiped out
		unitMemPool.clear();

		units.clear();

		for (int teamNum = 0; teamNum < MAX_TEAMS; teamNum++) {
			// reuse inner vectors when reloading
			// unitsByDefs[teamNum].clear();

			for (size_t defID = 0; defID < unitsByDefs[teamNum].size(); defID++) {
				unitsByDefs[teamNum][defID].clear();
			}
		}

		activeUnits.clear();
		deckUnits.clear();
		unitsToBeRemoved.clear();

		// only iterated by unsynced code, GetBuilderCAIs has no synced callers
		builderCAIs.clear();
	}
	{
		maxUnits = 0;
		maxUnitRadius = 0.0f;
	}
}


void CUnitHandler::DeleteScripts()
{
	RECOIL_DETAILED_TRACY_ZONE;
	// predelete scripts since they sometimes reference (pieces
	// of) models, which are already gone before KillSimulation
	for (CUnit* u: activeUnits) {
		u->DeleteScript();
	}
}


void CUnitHandler::InsertActiveUnit(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	idPool.AssignID(unit);

	assert(unit->id < units.size());
	assert(units[unit->id] == nullptr);

	#if 0
	// randomized insertion is supposed to break up peak loads
	// during the (staggered) SlowUpdate step, but also causes
	// more jumping around in memory for regular Updates
	// in larger games (where it would matter most) the order
	// of insertion is essentially guaranteed to be random by
	// interleaved player actions anyway, and if needed could
	// also be achieved by periodic shuffling
	const unsigned int insertionPos = gsRNG.NextInt(activeUnits.size());

	assert(insertionPos < activeUnits.size());
	activeUnits.insert(activeUnits.begin() + insertionPos, unit);

	// do not (slow)update the same unit twice if the new one
	// gets inserted behind our current iterator position and
	// right-shifts the rest
	activeSlowUpdateUnit += (insertionPos <= activeSlowUpdateUnit);
	activeUpdateUnit += (insertionPos <= activeUpdateUnit);

	#else
	activeUnits.push_back(unit);
	#endif

	units[unit->id] = unit;
	if (KT1::MusterGate::MayCarryDeck(*unit->unitDef)) deckUnits.push_back(unit); // KT1 hook: march cost
}


bool CUnitHandler::AddUnit(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// LoadUnit should make sure this is true
	assert(CanAddUnit(unit->id));

	InsertActiveUnit(unit);
	teamHandler.Team(unit->team)->AddUnit(unit, CTeam::AddBuilt);

	// 0 is not a valid UnitDef id, so just use unitsByDefs[team][0]
	// as an unsorted bin to store all units belonging to unit->team
	spring::VectorInsertUnique(GetUnitsByTeamAndDef(unit->team,                 0), unit, false);
	spring::VectorInsertUnique(GetUnitsByTeamAndDef(unit->team, unit->unitDef->id), unit, false);

	maxUnitRadius = std::max(unit->radius, maxUnitRadius);
	return true;
}


bool CUnitHandler::GarbageCollectUnit(unsigned int id)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (inUpdateCall)
		return false;

	assert(unitsToBeRemoved.empty());

	if (!QueueDeleteUnit(units[id]))
		return false;

	// only processes units[id]
	DeleteUnits();

	return (idPool.RecycleID(id));
}


void CUnitHandler::QueueDeleteUnits()
{
	ZoneScoped;
	// gather up dead units
	for (activeUpdateUnit = 0; activeUpdateUnit < activeUnits.size(); ++activeUpdateUnit) {
		QueueDeleteUnit(activeUnits[activeUpdateUnit]);
	}
}

bool CUnitHandler::QueueDeleteUnit(CUnit* unit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (!unit->deathScriptFinished)
		return false;

	// there are many ways to fiddle with "deathScriptFinished", so a unit may
	// arrive here not having been properly killed while isDead is still false
	// make sure we always call Killed; no-op if isDead was already set to true
	unit->ForcedKillUnit(nullptr, false, true);
	unitsToBeRemoved.push_back(unit);
	return true;
}


void CUnitHandler::DeleteUnits()
{
	ZoneScopedC(tracy::Color::Goldenrod);
	while (!unitsToBeRemoved.empty()) {
		DeleteUnit(unitsToBeRemoved.back());
		unitsToBeRemoved.pop_back();
	}
}

void CUnitHandler::DeleteUnit(CUnit* delUnit)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(delUnit->isDead);

	// we want to call RenderUnitDestroyed while the unit is still valid
	eventHandler.RenderUnitDestroyed(delUnit);

	const auto it = std::find(activeUnits.begin(), activeUnits.end(), delUnit);

	if (it == activeUnits.end()) {
		assert(false);
		return;
	}

	const int delUnitTeam = delUnit->team;
	const int delUnitType = delUnit->unitDef->id;

	teamHandler.Team(delUnitTeam)->RemoveUnit(delUnit, CTeam::RemoveDied);

	if (activeSlowUpdateUnit > std::distance(activeUnits.begin(), it))
		--activeSlowUpdateUnit;

	activeUnits.erase(it);
	std::erase(deckUnits, delUnit); // KT1 hook: march cost

	spring::VectorErase(GetUnitsByTeamAndDef(delUnitTeam,           0), delUnit);
	spring::VectorErase(GetUnitsByTeamAndDef(delUnitTeam, delUnitType), delUnit);

	KT1::SimHookCalls::UnitDeleted(delUnit); // KT1 hook: final cleanup after the death script, including reclaim
	SupComHalfRate::Forget(delUnit->id); // supcom (perf 2026-12-06): the id's sleep bits go with the unit
	idPool.FreeID(delUnit->id, true);

	units[delUnit->id] = nullptr;

	entt::entity delUnitEntity = delUnit->entityReference;

	CSolidObject::SetDeletingRefID(delUnit->id);
	CCommandAI::KT1SetGone(delUnit); // KT1 hook: IN2
	unitMemPool.free(delUnit);
	CSolidObject::SetDeletingRefID(-1);

	assert( Sim::registry.valid(delUnitEntity) );
	Sim::registry.destroy(delUnitEntity);
}

void CUnitHandler::UpdateUnitMoveTypes()
{
	SCOPED_TIMER("Sim::Unit::MoveType");

	GroundMoveSystem::Update();
	GeneralMoveSystem::Update();
	UnitTrapCheckSystem::Update();
}

namespace {
namespace Move = KT1::Core::Move;

// a synced script that hears of sight could change what a later unit's state is found from
bool Kt1LuaHearsSight()
{
	for (const char* name : {"UnitEnteredLos", "UnitLeftLos", "UnitEnteredRadar", "UnitLeftRadar"}) {
		if (luaRules != nullptr && luaRules->syncedLuaHandle.HasXCall(name)) return true;
		if (luaGaia != nullptr && luaGaia->syncedLuaHandle.HasXCall(name)) return true;
	}
	return false;
}

// KT1 (kt1steplight 256): all threads look whose sight state changes (they only read the units and the sight maps), then those few are set
// one after the other, in unit order and by the plain function, with their events. Who hears of them in the engine only draws or sounds.
// False: not used, the plain walk does it
bool Kt1LosStates(const std::vector<CUnit*>& units)
{
	if (!Move::Light(Move::LIGHT_SEEN) || units.size() < size_t(Move::LISTEN_FEW) || Kt1LuaHearsSight()) return false;
	static std::vector<char> changes;   // by place in the list
	changes.assign(units.size(), 0);
	const int sides = teamHandler.ActiveAllyTeams();
	for_mt_chunk(0, int(units.size()), [&units, sides](const int i) {
		char any = 0;
		for (int at = 0; at < sides && any == 0; ++at) any = units[i]->Kt1LosChanges(at);
		changes[i] = any;
	}, 1, 64);
	const bool check = Move::Light(Move::LIGHT_CHECK);
	for (size_t i = 0; i < units.size(); ++i) {
		if (check && changes[i] == 0)
			for (int at = 0; at < sides; ++at)
				if (units[i]->Kt1LosChanges(at)) LOG_L(L_ERROR, "[KT1Light] MISMATCH sight state of unit %d for side %d", units[i]->id, at);
		if (changes[i] == 0) continue;
		for (int at = 0; at < sides; ++at) units[i]->UpdateLosStatus(at);
	}
	return true;
}
} // namespace

void CUnitHandler::UpdateUnitLosStates()
{
	ZoneScopedC(tracy::Color::Goldenrod);
	if (Kt1LosStates(activeUnits)) return;
	for (CUnit* unit: activeUnits) {
		for (int at = 0; at < teamHandler.ActiveAllyTeams(); ++at) {
			unit->UpdateLosStatus(at);
		}
	}
}


void CUnitHandler::SlowUpdateUnits()
{
	SCOPED_TIMER("Sim::Unit::SlowUpdate");

	assert(activeSlowUpdateUnit >= 0);

	// reset the iterator every <UNIT_SLOWUPDATE_RATE> frames
	if ((gs->frameNum % UNIT_SLOWUPDATE_RATE) == 0)
		activeSlowUpdateUnit = 0;

	const size_t idxBeg = activeSlowUpdateUnit;
	const size_t maximumCnt = activeUnits.size() - idxBeg;
	const size_t logicalCnt = (activeUnits.size() / UNIT_SLOWUPDATE_RATE) + 1;
	const size_t indCnt = logicalCnt > maximumCnt ? maximumCnt : logicalCnt;
	const size_t idxEnd = idxBeg + indCnt;

	activeSlowUpdateUnit = idxEnd;
	// stagger the SlowUpdate's

	static std::vector<CUnit*> updateBoundingVolumeList;
	updateBoundingVolumeList.clear();
	{
		ZoneScopedN("Sim::Unit::SlowUpdateST");
		for (size_t i = idxBeg; i < idxEnd; ++i) {
			CUnit* unit = activeUnits[i];

			unit->SanityCheck();
			unit->SlowUpdate();
			if (!KT1::Tiers::Asleep(unit)) unit->SlowUpdateWeapons(); // KT1 hook: Tiers
			unit->SanityCheck();

			if (!unit->isDead && unit->localModel.GetBoundariesNeedsRecalc())
				updateBoundingVolumeList.emplace_back(unit);
		}
	}
	// Since the bounding volumes are calculated from the maximum piecematrix-offset piece vertices
	// They dont have much of an effect if updated late-ish.
	{
		ZoneScopedN("Sim::Unit::SlowUpdateMT");
		for_mt(0, updateBoundingVolumeList.size(), [](int i) {
			updateBoundingVolumeList[i]->localModel.UpdateBoundingVolume();
		});
	}
}

void CUnitHandler::UpdateUnits()
{
	SCOPED_TIMER("Sim::Unit::Update");

	// units created during the loop get their first update next frame
	const size_t activeUnitCount = activeUnits.size();
	{
	const KT1::StepCosts::Slice cost(KT1::StepCosts::SPUpdate);
	for (size_t i = 0; i < activeUnitCount; ++i) {
		CUnit* unit = activeUnits[i];

		unit->SanityCheck();
		unit->Update();

		// rate checked here, most units are not due and their move type stays untouched
		if (((gs->frameNum + unit->id) % modInfo.unitQuadPositionUpdateRate) == 0)
			unit->moveType->UpdateCollisionMap();

		// unsynced; done on-demand when drawing unit
		// unit->UpdateLocalModel();
		unit->SanityCheck();

		assert(activeUnits[i] == unit);
	}
	}

	static std::array<unsigned int, MAX_UNITS> physicalStateChanges;

	{
		SCOPED_TIMER("Sim::Unit::UpdateWeaponVectors");
		const KT1::StepCosts::Slice cost(KT1::StepCosts::SPVectors);

		// one parallel pass for both, so the worker threads are woken only once
		/* Unit list is ordered by creation, so stuff like windgens (which cost very
		 * little to process) tends to accumulate at the front and would all be taken
		 * by the same thread with large chunks. Cap chunk size to even things out */
		for_mt_chunk(0, activeUnits.size(), [this, activeUnitCount](const int idx) {
			CUnit* unit = activeUnits[idx];

			if (static_cast<size_t>(idx) < activeUnitCount)
				physicalStateChanges[idx] = unit->UpdateState();

			if (!KT1::Tiers::Asleep(unit)) unit->UpdateWeaponVectors(); // KT1 hook: Tiers
		}, 1, 64);
	}

	const KT1::StepCosts::Slice cost(KT1::StepCosts::SPEvents);
	// sent in unit order; flipping the changed bits back gives the previous state
	for (size_t i = 0; i < activeUnitCount; ++i) {
		if (physicalStateChanges[i] == 0)
			continue;

		CUnit* unit = activeUnits[i];
		unit->SendPhysicalStateEvents(unit->physicalState ^ physicalStateChanges[i]);
	}
}

void CUnitHandler::UpdateUnitWeapons()
{
	SCOPED_TIMER("Sim::Unit::Weapon");
	for (activeUpdateUnit = 0; activeUpdateUnit < activeUnits.size(); ++activeUpdateUnit) {
		activeUnits[activeUpdateUnit]->UpdateWeapons();
	}
}

void CUnitHandler::UpdatePreFrame()
{
	SCOPED_TIMER("Sim::Unit::UpdatePreFrame");
	inUpdateCall = true;

	// supcom (SIM-CUTS-RANKED #2, 2026-11-24): in parallel. Each task writes only its own unit's render-only fields
	// (supcomSavedMat, preFrameTra, its pieces' prevModelSpaceTra, and lazily refreshed piece matrices that hold the
	// same values a serial pass computes); nothing synced reads them. Same chunking as UpdateUnitWeaponVectors.
	const bool light = Move::Light(Move::LIGHT_SAVED), check = Move::Light(Move::LIGHT_CHECK);
	for_mt_chunk(0, activeUnits.size(), [this, light, check](const int idx) {
		CUnit* unit = activeUnits[idx];
		if (!SupComUnitUnchanged(unit)) { // supcom: SupComUnitStatic.h
			if (!KT1::PosePause::Wanted(unit->id)) { // KT1 hook: PosePause. Its place is kept, its pieces are not
				unit->preFrameTra = Transform{ CQuaternion::MakeFrom(unit->GetTransformMatrix(true)), unit->pos };
				return;
			}
			Kt1SavePrevFrame(unit, light, check);
		}
		KT1::PosePause::Kept(unit->id, gs->frameNum);
	}, 1, 64);

	inUpdateCall = false;
}

void CUnitHandler::Update()
{
	inUpdateCall = true;

	DeleteUnits();
	UpdateUnitMoveTypes();
	KT1::StepCosts::Mark(KT1::StepCosts::General);
	CSupComGroundMoveType::FlushCoastPolls(); // supcom
	SupComUnitPass::Update(); // supcom: the unit pass (SupComUnitPass.h)
	QueueDeleteUnits();
	KT1::StepCosts::Mark(KT1::StepCosts::Pass);
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::SPSight); UpdateUnitLosStates(); }
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::SPSlow); SlowUpdateUnits(); }
	UpdateUnits();
	KT1::StepCosts::Mark(KT1::StepCosts::Units);
	UpdateUnitWeapons();
	KT1::StepCosts::Mark(KT1::StepCosts::Weapons);

	inUpdateCall = false;
}

void CUnitHandler::UpdatePostAnimation()
{
	SCOPED_TIMER("Sim::Unit::UpdatePostAnimation");
	inUpdateCall = true;

	const std::vector<char>* done = KT1::GroundStance::UpdateAhead(activeUnits); // KT1 hook: kt1steplight 128
	for (size_t i = 0; i < activeUnits.size(); ++i) {
		CUnit* unit = activeUnits[i];
		if (done == nullptr || (*done)[i] == 0) KT1::GroundStance::Update(*unit); // KT1 hook: feet on uneven ground, before anything rides on a piece
		unit->UpdateTransportees();
	}

	inUpdateCall = false;
}

void CUnitHandler::AddBuilderCAI(CBuilderCAI* b)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// called from CBuilderCAI --> owner is already valid
	builderCAIs[b->owner->id] = b;
}

void CUnitHandler::RemoveBuilderCAI(CBuilderCAI* b)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// called from ~CUnit --> owner is still valid
	assert(b->owner != nullptr);
	builderCAIs.erase(b->owner->id);
}


void CUnitHandler::ChangeUnitTeam(CUnit* unit, int oldTeamNum, int newTeamNum)
{
	RECOIL_DETAILED_TRACY_ZONE;
	spring::VectorErase       (GetUnitsByTeamAndDef(oldTeamNum,                 0), unit       );
	spring::VectorErase       (GetUnitsByTeamAndDef(oldTeamNum, unit->unitDef->id), unit       );
	spring::VectorInsertUnique(GetUnitsByTeamAndDef(newTeamNum,                 0), unit, false);
	spring::VectorInsertUnique(GetUnitsByTeamAndDef(newTeamNum, unit->unitDef->id), unit, false);
}


bool CUnitHandler::CanBuildUnit(const UnitDef* unitdef, int team) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (teamHandler.Team(team)->AtUnitLimit())
		return false;

	return (NumUnitsByTeamAndDef(team, unitdef->id) < unitdef->maxThisUnit);
}

unsigned int CUnitHandler::CalcMaxUnits() const
{
	RECOIL_DETAILED_TRACY_ZONE;
	unsigned int n = 0;

	for (unsigned int i = 0; i < teamHandler.ActiveTeams(); i++) {
		n += teamHandler.Team(i)->GetMaxUnits();
	}

	return n;
}

