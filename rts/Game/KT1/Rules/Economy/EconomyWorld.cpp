/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: what the settle reads from the engine and what it writes back. Writes run only on a live system (Close
// returns before them in check mode); SetBase is asked by Lua and asks MayWrite.

#include "EconomySystem.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "Game/KT1/Core/Shields/ShieldState.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/KT1/Rules/Relations/RelationsApi.h"
#include "Game/KT1/Rules/StillHide/StillHideApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::Economy {

namespace {

namespace CE = Core::Economy;

float Value(const LuaRulesParams::Params& params, const std::string& name, float fallback) {
	const auto it = params.find(name);
	if (it == params.end()) return fallback;
	const float* number = std::get_if<float>(&it->second.value);
	return number != nullptr ? *number : fallback;
}

// as Spring.SetTeamRulesParam(team, name, value, { allied = true }) writes it
void SetParam(CTeam& team, const std::string& name, float value) {
	LuaRulesParams::Param& p = team.modParams[name];
	p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
	p.value.emplace<float>(value);
}

// a bubble shield unit riding a transport: its upkeep stops with the shield (the carried test of KT1Shields.cpp)
bool CarriedShield(const CUnit& u) {
	if (u.GetTransporter() == nullptr || ShieldsApi::Finishing(u.id)) return false;
	const auto& cp = u.unitDef->customParams;
	const auto kind = cp.find("shd_kind");
	const auto upkeep = cp.find("eco_upkeep_energy");
	if (kind == cp.end() || upkeep == cp.end()) return false;
	return CE::CarriedShieldUpkeepStops(true, Core::Shields::OffWhenCarried(Core::Shields::KindOf(kind->second)),
		std::strtof(upkeep->second.c_str(), nullptr));
}

int Radius(float range) { return std::clamp(static_cast<int>(range), 0, MAX_UNIT_SENSOR_RADIUS); }

// the engine's team statistics, which the score and end screens read: one settle's worth
void AddStats(CTeam& team, const CE::Army& a) {
	// Saved with the team's allied rules parameters. These are cumulative
	// counters, independent of the smoothed per-second HUD readings.
	static const std::string requestM = "eco_request_total_m", requestE = "eco_request_total_e";
	static const std::string peakM = "eco_peak_storage_m", peakE = "eco_peak_storage_e";
	CE::ArmyTotals totals{
		{Value(team.modParams, requestM, 0), Value(team.modParams, requestE, 0)},
		{Value(team.modParams, peakM, 0), Value(team.modParams, peakE, 0)}
	};
	totals.Include(a);
	SetParam(team, requestM, totals.requested.m);
	SetParam(team, requestE, totals.requested.e);
	SetParam(team, peakM, totals.peakStorage.m);
	SetParam(team, peakE, totals.peakStorage.e);
	if (!a.active) return;
	TeamStatistics& s = team.GetCurrentStats();
	s.metalProduced += a.income.m;                                  // KT1 lint: allow direct-write a live system only (Close)
	s.energyProduced += a.income.e;                                 // KT1 lint: allow direct-write a live system only (Close)
	s.metalUsed += a.drawn.m;                                       // KT1 lint: allow direct-write a live system only (Close)
	s.energyUsed += a.drawn.e;                                      // KT1 lint: allow direct-write a live system only (Close)
	s.metalSent += a.given.m;                                       // KT1 lint: allow direct-write a live system only (Close)
	s.energySent += a.given.e;                                      // KT1 lint: allow direct-write a live system only (Close)
	s.metalReceived += a.received.m;                                 // KT1 lint: allow direct-write a live system only (Close)
	s.energyReceived += a.received.e;                               // KT1 lint: allow direct-write a live system only (Close)
	const CE::Amounts wasted = a.Excess();
	s.metalExcess += wasted.m;                                      // KT1 lint: allow direct-write a live system only (Close)
	s.energyExcess += wasted.e;                                     // KT1 lint: allow direct-write a live system only (Close)
}

} // namespace

bool EngineWorld::Active(int32_t unit) const {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return true;
	// PARITY:Unit.lua:4661-4709 stored in a carrier that switches its cargo off, or riding a unit stored there
	const CUnit* ride = u->GetTransporter();
	if (u->kt1Stored || (ride != nullptr && ride->kt1Stored) || CarriedShield(*u)) return false;
	if (StillHideApi::Hides(u->unitDef->id)) return StillHideApi::Hidden(unit);   // PARITY:DS-000211 its upkeep runs only while it is hidden
	if (!Toggles::Active()) return u->activated;
	const uint32_t taken = AbilitiesApi::LockedSwitches(unit);   // V19: a switch taken away asks for no upkeep of its own
	return CE::UpkeepActive(unit, u->activated, [taken](int32_t id, Core::Toggles::Cap cap) {
		return (Toggles::Test(id, cap) || Toggles::Allowed(id, cap)) && (taken & Core::Toggles::Value(cap)) == 0;
	}, Toggles::Working);
}

int32_t EngineWorld::Team(int32_t unit) const {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->team : -1;
}

bool EngineWorld::Upgrading(int32_t unit) const { return EcoFrameApi::Active() && EcoFrameApi::Upgrading(unit); }
bool EngineWorld::Paused(int32_t unit) const {
	const CUnit* u = Doors::Unit(unit);
	return u != nullptr && Doors::Paused(*u);
}

int32_t EngineWorld::Payer(const CE::Request& r) const {
	const int32_t unit = AbilitiesApi::Payer(r.consumer, r.tag);
	const int32_t payer = unit == CE::NO_UNIT ? r.unit : unit;
	return payer == CE::NO_UNIT || Paused(payer) ? CE::NO_UNIT : payer;   // paused, an ask in its name is a helper's
}

bool EngineWorld::Free(int32_t team) const { return team >= 0 && static_cast<size_t>(team) < facts.free.size() && facts.free[team] != 0; }

bool EngineWorld::Human(int32_t team) const { return MatchEndApi::Human(team); }

// the start script's Advantage or IncomeMultiplier for the team
float EngineWorld::IncomeScale(int32_t team) const {
	return teamHandler.IsValidTeam(team) ? teamHandler.Team(team)->GetIncomeMultiplier() : 1.0f;
}

CE::Amounts EngineWorld::Stored(int32_t team) const {
	const ::CTeam* t = teamHandler.Team(team);
	return {t->res.metal, t->res.energy};
}

// DS-000264: what a capacity loss cut off since the last settle
CE::Amounts EngineWorld::Lost(int32_t team) const {
	const ::CTeam* t = teamHandler.Team(team);
	return {t->resCut.metal, t->resCut.energy};
}

CE::Amounts EngineWorld::Storage(int32_t team) const {
	const ::CTeam* t = teamHandler.Team(team);
	return {t->resStorage.metal, t->resStorage.energy};
}

// REQ MCH-004 R4: the team rules param (a test's override), else MATCH's switch, else the setup's default
bool EngineWorld::Passes(int32_t team) const {
	const float param = Value(teamHandler.Team(team)->modParams, "overflow_on", -1);
	if (param >= 0) return param == 1;
	if (static_cast<size_t>(team) < facts.overflow.size() && facts.overflow[team] >= 0) return facts.overflow[team] != 0;
	return facts.overflowDefault;
}

bool EngineWorld::Takes(int32_t from, int32_t to) const {
	return RelationsApi::MayShare(from, to);
}

// KT1 hot
void System::WriteStores() {
	for (int32_t team = 0; team < step.Teams(); ++team) {
		::CTeam* t = teamHandler.Team(team);
		AddStats(*t, step.ArmyOf(team));
		t->resCut = {};   // DS-000264: offered by this settle, or lost
		if (!step.ArmyOf(team).active) continue;
		const CE::Amounts store = step.Store(team);
		t->res.metal = std::min(t->resStorage.metal, store.m);     // KT1 lint: allow direct-write a live system only (Close)
		t->res.energy = std::min(t->resStorage.energy, store.e);   // KT1 lint: allow direct-write a live system only (Close)
	}
	RelationsApi::BookOverflow(step);
}

void System::WriteFields() {
	for (const CE::FieldWrite& write : step.FieldWrites()) {
		CUnit* u = unitHandler.GetUnit(write.unit);
		if (u == nullptr) continue;
		if (write.sonar) u->sonarRadius = Radius(write.range);     // KT1 lint: allow direct-write a live system only (Close)
		else u->radarRadius = Radius(write.range);                 // KT1 lint: allow direct-write a live system only (Close)
		losHandler->KT1MarkSensors(u);
	}
}

void System::WriteParams() {
	for (int32_t team = 0; team < step.Teams(); ++team) {
		::CTeam& t = *teamHandler.Team(team);
		const bool active = step.ArmyOf(team).active;
		// Clear previously published values after the last producer or consumer disappears.
		if (!active && t.modParams.find("eco_income_m") == t.modParams.end()) continue;
		const CE::Spend spend = step.SpendOf(team);
		SetParam(t, "eco_income_m", active ? step.Income(team, CE::MASS, world) : 0.0f);
		SetParam(t, "eco_income_e", active ? step.Income(team, CE::ENERGY, world) : 0.0f);
		SetParam(t, "eco_request_m", spend.requested.m);
		SetParam(t, "eco_request_e", spend.requested.e);
		SetParam(t, "eco_granted_m", spend.granted.m);
		SetParam(t, "eco_granted_e", spend.granted.e);
	}
}

// REQ ECO-001 R2: the army's maximum is the base plus the storage of its finished units
void System::SetBase(int team, CE::Amounts storage) {
	if (!teamHandler.IsValidTeam(team) || Checking() || !Check::MayWrite()) return;
	CE::Amounts sum;
	for (const CUnit* u : unitHandler.GetUnitsByTeam(team)) {
		if (u->buildProgress < 1 || u->isDead) continue;   // a dying unit has given its storage back already
		sum.m = sum.m + u->unitDef->storage.metal;
		sum.e = sum.e + u->unitDef->storage.energy;
	}
	::CTeam* t = teamHandler.Team(team);
	t->resStorage.metal = std::max(0.0f, storage.m + sum.m);       // KT1 lint: allow direct-write MayWrite is asked above
	t->resCut.metal += std::max(0.0f, t->res.metal - t->resStorage.metal);   // DS-000264: offered to allies at the next settle
	t->res.metal = std::min(t->res.metal, t->resStorage.metal);    // KT1 lint: allow direct-write MayWrite is asked above
	t->resStorage.energy = std::max(0.0f, storage.e + sum.e);      // KT1 lint: allow direct-write MayWrite is asked above
	t->resCut.energy += std::max(0.0f, t->res.energy - t->resStorage.energy);
	t->res.energy = std::min(t->res.energy, t->resStorage.energy); // KT1 lint: allow direct-write MayWrite is asked above
}

} // namespace KT1::Economy
