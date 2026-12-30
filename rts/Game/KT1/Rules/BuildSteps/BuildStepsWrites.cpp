/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: what the walk writes to the engine, each as game_eco.lua's Spring call does it. Every write asks
// MayWrite() first: in check mode nothing is written. The economy is spent only through EconomyApi.h.

#include "BuildStepsSystem.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"

#include <algorithm>
#include <array>

#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Rules/UnitCap/UnitCapApi.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Host/SimContext.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitLoader.h"
#include "System/Log/ILog.h"

namespace KT1::BuildSteps {

const char* ParamName(CB::Param param);   // BuildStepsWorld.cpp

namespace {

constexpr float LEAST_MAX_HEALTH = 0.1f;    // DESIGN: Spring.SetUnitMaxHealth's floor
constexpr float RECLAIM_TIME = 1.0f;        // DESIGN: the reclaim time game_eco.lua writes
constexpr int ALLIED_PARAM = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;

SimContext Context() {
	static const Core::SimHost::EventBatch NONE;
	return {gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
}

CUnit* Writable(CB::UnitId unit) { return Check::MayWrite() ? unitHandler.GetUnit(unit) : nullptr; }

} // namespace

CB::ShieldWork EngineWorld::ShieldOf(CB::UnitId unit) {
	CB::ShieldWork aid;
	float max = 0;
	if (!ShieldsApi::Room(unit, aid.room, max, &aid.perWork) || !(aid.perWork > 0)) return {};
	return aid;
}

void EngineWorld::RepairShield(CB::UnitId unit, float amount) {
	if (Writable(unit) != nullptr) ShieldsApi::TopUp(unit, amount);
}

CB::FuelWork EngineWorld::FuelOf(CB::UnitId unit) {
	CB::FuelWork tank;
	return FuelApi::Room(unit, tank.room, tank.perSecond) ? tank : CB::FuelWork{};
}

bool EngineWorld::HelpsUpgrade(CB::UnitId builder, CB::UnitId target) {
	return AbilitiesApi::HelpsInstall(builder, target) || EcoFrameApi::HelpsUpgrade(builder, target);
}

void EngineWorld::Refuel(CB::UnitId unit, float seconds) {
	if (Writable(unit) != nullptr) FuelApi::Add(unit, seconds);
}

void EngineWorld::SetHealth(CB::UnitId unit, float health) {
	if (CUnit* u = Writable(unit)) u->health = std::clamp(health, 0.0f, u->maxHealth);   // KT1 lint: allow direct-write Writable asks MayWrite
}

// health first, then the progress: finishing raises UnitFinished with the new health in place
void EngineWorld::SetBuild(CB::UnitId unit, float health, float progress) {
	CUnit* u = Writable(unit);
	if (u == nullptr) return;
	u->health = std::clamp(health, 0.0f, u->maxHealth);                       // KT1 lint: allow direct-write Writable asks MayWrite
	if ((u->buildProgress = std::clamp(progress, 0.0f, 1.0f)) >= 1.0f) u->FinishedBuilding(false);   // KT1 lint: allow direct-write Writable asks MayWrite
	else u->TurnIntoNanoframe();
}

void EngineWorld::SetMaxHealth(CB::UnitId unit, float health) {
	CUnit* u = Writable(unit);
	if (u == nullptr) return;
	u->maxHealth = std::max(LEAST_MAX_HEALTH, health);               // KT1 lint: allow direct-write Writable asks MayWrite
	u->health = std::min(u->maxHealth, u->health);                   // KT1 lint: allow direct-write Writable asks MayWrite
}

void EngineWorld::SetCapture(CB::UnitId unit, float progress) {
	if (CUnit* u = Writable(unit)) u->captureProgress = progress;    // KT1 lint: allow direct-write Writable asks MayWrite
}

void EngineWorld::Destroy(CB::UnitId unit) {
	if (CUnit* u = Writable(unit))
		u->ForcedKillUnit(nullptr, false, true, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write Writable asks MayWrite
}

// A feature step can still settle after STOP. Only a current, single-target
// order gets the cue. Keep the reward and removal independent of presentation.
void EngineWorld::ReclaimCue(CB::UnitId builder, int32_t target, bool feature) {
	if (!Check::MayWrite()) return;
	const auto visibleObject = [](const CUnit* u) {
		return u && !u->isDead && !u->noDraw && !u->IsInVoid() && !u->IsCloaked() &&
			!IntelCoverageApi::Cloaked(u->id, false) && !IntelCoverageApi::InCloakField(u->id);
	};
	const CUnit* worker = unitHandler.GetUnit(builder);
	if (!visibleObject(worker) || Paused(builder)) return;
	const auto order = Order(builder);
	const int arg = target + (feature ? static_cast<int>(unitHandler.MaxUnits()) : 0);
	if (!order.reclaim || order.params != 1 || order.first != static_cast<float>(arg)) return;

	const CFeature* f = feature ? featureHandler.GetFeature(target) : nullptr;
	const CUnit* u = feature ? nullptr : unitHandler.GetUnit(target);
	if (feature ? (!f || f->deleteMe || f->noDraw || f->IsInVoid()) : !visibleObject(u)) return;
	const float3& at = feature ? f->midPos : u->midPos;
	Core::Fx::ReclaimEnd cue;
	cue.pos = {at.x, at.y, at.z};
	const int count = std::min(teamHandler.ActiveAllyTeams(), Core::Fx::SEEN_ALLY_TEAMS);
	for (int i = 0; i < count; ++i) {
		if (!worker->IsInLosForAllyTeam(i) || (u && !u->IsInLosForAllyTeam(i))) continue;
		if (f && !IntelCoverageApi::OrdinarySeen(i, at.x, at.y, at.z)) continue;
		if (IntelCoverageApi::PointSeen(i, at.x, at.y, at.z, true)) cue.seen |= 1u << i;
	}
	DisplayEvents::Send(cue);
}

// The cause tells the rules that a reclaim took it: Rules/Exp leaves a giant's energy being at once (XSL0401_Script.lua:38-44)
void EngineWorld::DestroyReclaimed(CB::UnitId unit) {
	if (CUnit* u = Writable(unit))
		u->ForcedKillUnit(nullptr, false, true, -CSolidObject::DAMAGE_RECLAIMED);   // KT1 lint: allow direct-write Writable asks MayWrite
}

namespace {
bool Capturable(const CUnit& u) {   // as the walk's DefFacts.capturable and UnitFacts.noCapture
	const auto it = u.unitDef->customParams.find("eco_capturable");
	return u.unitDef->capturable && !(it != u.unitDef->customParams.end() && it->second == "0")
		&& Doors::ParamOf(u, "eco_capturable", 1) != 0;
}
}

// DS-000045 (PARITY:faf-re Sim::TransferUnit, Unit.lua OnCaptured): cargo that cannot be captured dies; the rest is the
// captor's and leaves the old transport before its destroy, so ReleaseTransportees and the cargo death rule find none
CB::HeldCargo EngineWorld::HoldCargo(CB::UnitId transport, int32_t team) {
	CB::HeldCargo held;
	CUnit* t = Writable(transport);   // KT1 lint: allow direct-write Writable asks MayWrite
	if (t == nullptr) return held;
	const std::vector<CUnit::TransportedUnit> aboard = t->transportedUnits;
	for (const CUnit::TransportedUnit& c : aboard) {
		if (c.unit == nullptr || c.unit->isDead) continue;
		if (!CB::CargoSurvivesCapture(Capturable(*c.unit), false)) { c.unit->KillUnit(nullptr, false, false); continue; }   // KT1 lint: allow direct-write MayWrite asked above
		if (!t->DetachUnit(c.unit)) continue;                                               // KT1 lint: allow direct-write MayWrite asked above
		c.unit->ChangeTeam(team, CUnit::ChangeCaptured);                                    // KT1 lint: allow direct-write MayWrite asked above
		held.aboard.push_back(c.unit->id);
		held.pieces.push_back(c.piece);
	}
	if (Carry* carry = Carry::Find()) {
		auto& s = carry->state;
		const auto it = s.stored.find(transport);
		const std::vector<int32_t> list = it != s.stored.end() ? it->second : std::vector<int32_t>{};
		for (const int32_t a : list) {
			CUnit* u = unitHandler.GetUnit(a);
			if (u == nullptr || u->isDead) continue;
			if (!CB::CargoSurvivesCapture(Capturable(*u), true)) { u->KillUnit(nullptr, false, false); continue; }   // KT1 lint: allow direct-write MayWrite asked above
			u->ChangeTeam(team, CUnit::ChangeCaptured);                              // KT1 lint: allow direct-write MayWrite asked above
			held.stored.push_back(a);
		}
		s.stored.erase(transport);   // re-keyed to the successor in BoardCargo; hidden and parked as they were
	}
	return held;
}

void EngineWorld::BoardCargo(CB::UnitId successor, const CB::HeldCargo& held) {
	CUnit* t = Writable(successor);   // KT1 lint: allow direct-write Writable asks MayWrite
	if (t == nullptr) return;
	for (size_t i = 0; i < held.aboard.size(); ++i)
		if (CUnit* c = unitHandler.GetUnit(held.aboard[i]); c != nullptr && !c->isDead)
			t->AttachUnit(c, held.pieces[i]);   // KT1 lint: allow direct-write MayWrite asked above
	Carry* carry = Carry::Find();
	if (carry == nullptr) return;
	for (const int32_t a : held.stored) {
		const CUnit* u = unitHandler.GetUnit(a);
		if (u == nullptr || u->isDead) continue;
		carry->state.stored[successor].push_back(a);
		carry->state.carrierOf[a] = successor;
	}
}

bool EngineWorld::MayCreate(int32_t defID, int32_t team) {
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defID);
	return def != nullptr && teamHandler.IsValidTeam(team) && unitHandler.CanBuildUnit(def, team)
		&& UnitCapApi::AllowBuild(defID, team);
}

CB::UnitId EngineWorld::Create(int32_t defID, const CB::Place& place, int32_t facing, int32_t team) {
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defID);
	if (!Check::MayWrite() || def == nullptr || !teamHandler.IsValidTeam(team) || !unitHandler.CanBuildUnit(def, team))
		return CB::NONE;
	UnitLoadParams params;
	params.unitDef = def;
	params.builder = nullptr;
	params.pos = float3(place.x, place.y, place.z);
	params.speed = ZeroVector;
	params.unitID = -1;                       // KT1 lint: allow number-label the engine picks the id
	params.teamID = team;
	params.facing = facing;
	params.beingBuilt = false;
	params.flattenGround = true;
	CUnit* unit = unitLoader->LoadUnit(params);   // KT1 lint: allow direct-write MayWrite is asked above
	if (unit == nullptr) return CB::NONE;
	unit->SetSoloBuilder(nullptr, def);
	return unit->id;
}

void EngineWorld::DestroyFeature(int32_t feature) {
	CFeature* f = Check::MayWrite() ? featureHandler.GetFeature(feature) : nullptr;
	if (f != nullptr) featureHandler.DeleteFeature(f);               // KT1 lint: allow direct-write MayWrite is asked above
}

// as Spring.SetFeatureResources(feature, m, e, 1, progress, maxima)
void EngineWorld::SetFeature(int32_t feature, CB::Amounts left, float progress, CB::Amounts maxima) {
	CFeature* f = Check::MayWrite() ? featureHandler.GetFeature(feature) : nullptr;
	if (f == nullptr) return;
	f->defResources.metal = std::max(0.0f, maxima.m);
	f->defResources.energy = std::max(0.0f, maxima.e);
	f->resources.metal = std::clamp(left.m, 0.0f, f->defResources.metal);
	f->resources.energy = std::clamp(left.e, 0.0f, f->defResources.energy);
	f->reclaimTime = RECLAIM_TIME;
	f->reclaimLeft = std::clamp(progress, 0.0f, 1.0f);
}

CB::Amounts EngineWorld::BuildFactors(CB::UnitId unit) {
	CB::Amounts factors{1, 1};
	Economy::DiscountBuild(unit, factors.m, factors.e);
	return factors;
}

void EngineWorld::Request(int32_t team, CB::Amounts amount, CB::UnitId unit, uint32_t tag) {
	Economy::Request(Context(), team, amount, consumer, unit, tag);
}

void EngineWorld::Gain(int32_t team, CB::Amounts amount) { Economy::Gain(Context(), team, amount); }

// as Spring.GiveOrderToUnit(builder, CMD.INSERT, { 0, CMD.RECLAIM, 0, feature + Game.maxUnits }, CMD.OPT_ALT); behind the
// pause of a paused builder, which drains a unit to its end but takes nothing from the wreck
void EngineWorld::ReclaimOrder(CB::UnitId builder, int32_t feature) {
	CUnit* u = Writable(builder);
	if (u == nullptr) return;
	Command c(CMD_INSERT, ALT_KEY);
	c.PushParam(Doors::Paused(*u) ? 1 : 0);
	c.PushParam(CMD_RECLAIM);
	c.PushParam(0);
	c.PushParam(static_cast<float>(feature + static_cast<int>(unitHandler.MaxUnits())));
	u->commandAI->GiveCommand(c, -1, true, true);   // KT1 lint: allow direct-write,number-label Writable asks MayWrite; no player
}

// DS-000093: the order a refused capture leaves behind finishes, as FAF ends it on the first refused transfer
void EngineWorld::EndCapture(CB::UnitId captor, CB::UnitId target) {
	CUnit* u = Writable(captor);
	if (u == nullptr || u->commandAI == nullptr) return;
	const CCommandQueue& q = u->commandAI->commandQue;
	if (q.empty() || q.front().GetID() != CMD_CAPTURE || q.front().GetNumParams() != 1
			|| static_cast<CB::UnitId>(q.front().GetParam(0)) != target) return;
	u->commandAI->FinishCommand();   // KT1 lint: allow direct-write Writable asks MayWrite
}

void EngineWorld::Reclaimed(CB::UnitId builder, float metal, float energy) {
	CUnit* u = Doors::Unit(builder);
	if (u == nullptr || !(metal > 0.0f || energy > 0.0f)) return;
	Doors::Param(*u, "kt1_reclaimed_m", Doors::ParamOf(*u, "kt1_reclaimed_m", 0.0f) + metal);
	Doors::Param(*u, "kt1_reclaimed_e", Doors::ParamOf(*u, "kt1_reclaimed_e", 0.0f) + energy);
}

void EngineWorld::UnitValue(CB::UnitId unit, CB::Param param, float value) {
	CUnit* u = Writable(unit);
	if (u == nullptr) return;
	LuaRulesParams::Param& p = u->modParams[ParamName(param)];       // KT1 lint: allow direct-write Writable asks MayWrite
	p.los = ALLIED_PARAM;
	p.value.emplace<float>(value);
}

void EngineWorld::SetTeamValue(int32_t team, CB::Param param, float value, bool allied) {
	if (!Check::MayWrite() || !teamHandler.IsValidTeam(team)) return;
	LuaRulesParams::Param& p = teamHandler.Team(team)->modParams[ParamName(param)];   // KT1 lint: allow direct-write MayWrite is asked above
	if (allied) p.los = ALLIED_PARAM;
	p.value.emplace<float>(value);
}

void EngineWorld::Rolled(const CB::RollLine& line) {
	const CUnit* u = unitHandler.GetUnit(line.unit);
	LOG("[ROLL] fac=%d unit=%s release_to_clear=%.2f clear_dist=%.1f travelled=%.1f checks_at=%.2f extra=%.2f restart=%.2f",
		line.factory, u != nullptr ? u->unitDef->name.c_str() : "?", line.releaseToClear, line.clearDistance,
		line.travelled, line.checkS, line.extraS, line.restartS);
}

void EngineWorld::Note(CB::Column column, int32_t id, int32_t index, float value) {
	if (!Trace::On(NAME)) return;
	const std::array<float, 1> values{value};
	Trace::Output(NAME, CB::COLUMN_NAMES[static_cast<size_t>(column)], {id, index, 0}, values);
}

} // namespace KT1::BuildSteps
