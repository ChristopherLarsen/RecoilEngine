/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: what the walk reads from the engine, each answer what game_eco.lua's Spring call gives.

#include "BuildStepsSystem.h"

#include <algorithm>

#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Core/Lifecycle/Regen.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1::BuildSteps {

namespace {

const char* const PARAM_NAMES[] = {"hold_reason", "work_pct", "reclaim_full", "reclaim_full_m", "reclaim_rate_m",
	"reclaim_total_m", "reclaim_rate_e", "reclaim_total_e"};

const CFactoryCAI* FactoryOrders(const CUnit& unit) { return dynamic_cast<const CFactoryCAI*>(unit.commandAI); }

// a unit's own queue: for a factory the orders its new units get (Spring.GetUnitCommands)
const CCommandQueue& Own(const CUnit& unit) {
	const CFactoryCAI* factory = FactoryOrders(unit);
	return factory != nullptr ? factory->newUnitCommands : unit.commandAI->commandQue;
}

} // namespace

const char* ParamName(CB::Param param) { return PARAM_NAMES[static_cast<size_t>(param)]; }

bool Paused(const CUnit& unit) {
	return Doors::Paused(unit);
}

CB::CaptureCargo EngineWorld::CargoOf(CB::UnitId unit) {
	CB::CaptureCargo result;
	if (const CUnit* u = unitHandler.GetUnit(unit)) {
		for (const auto& cargo : u->transportedUnits) {
			if (cargo.unit != nullptr && !cargo.unit->isDead) result.defs.push_back(cargo.unit->unitDef->id);
		}
	}
	return result;
}

bool EngineWorld::Allied(int32_t team, int32_t other) {
	return teamHandler.IsValidTeam(team) && teamHandler.IsValidTeam(other) && teamHandler.AlliedTeams(team, other);
}

CB::UnitFacts EngineWorld::Unit(CB::UnitId unit) {
	CB::UnitFacts f;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return f;
	f.exists = true;
	f.dead = u->isDead;
	f.beingBuilt = u->beingBuilt;
	f.def = u->unitDef->id;
	f.team = u->team;
	f.facing = u->buildFacing;
	f.health = u->health;
	f.maxHealth = u->maxHealth;
	f.progress = u->buildProgress;
	f.airborne = u->unitDef->canfly && u->IsInAir();
	f.regenPerSecond = u->unitDef->autoHeal / (UNIT_SLOWUPDATE_RATE * INV_GAME_SPEED) + Core::Lifecycle::UpgradeRegen(u->modParams);
	// Synced scripts can protect a particular unit with a zero rules parameter. Clearing
	// the flag restores the blueprint policy, including commander exemptions.
	f.noCapture = Doors::ParamOf(*u, "eco_capturable", 1) == 0;
	f.noReclaim = Doors::ParamOf(*u, "eco_reclaimable", 1) == 0;
	return f;
}

CB::Place EngineWorld::Where(CB::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return {};
	return {u->pos.x, u->pos.y, u->pos.z, u->speed.w, u->radius, u->frontdir.x, u->frontdir.z};
}

CB::UnitId EngineWorld::Building(CB::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CBuilder* builder = dynamic_cast<const CBuilder*>(u);
	if (builder != nullptr && builder->curBuild != nullptr) return builder->curBuild->id;
	const CFactory* factory = dynamic_cast<const CFactory*>(u);
	if (factory != nullptr && factory->curBuild != nullptr) return factory->curBuild->id;
	return CB::NONE;
}

bool EngineWorld::Paused(CB::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr && (u->beingBuilt || u->IsStunned() || u->GetTransporter() != nullptr || BuildSteps::Paused(*u));
}

bool EngineWorld::Queued(CB::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CFactoryCAI* factory = u != nullptr ? FactoryOrders(*u) : nullptr;
	return factory != nullptr && !factory->commandQue.empty();
}

bool EngineWorld::HasOrders(CB::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u == nullptr || !Own(*u).empty();
}

CB::Guards EngineWorld::GuardsOf(CB::UnitId unit) {
	CB::Guards g;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return g;
	const int32_t target = Core::Builders::ActiveGuard(Own(*u), CB::GUARDS, CMD_GUARD, CMD_MOVE);
	if (target != CB::NONE) g.target[g.count++] = target;
	return g;
}

CB::CommandFacts EngineWorld::Order(CB::UnitId unit) {
	CB::CommandFacts f;
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || Own(*u).empty()) return f;
	const CCommandQueue& orders = Own(*u);
	const bool pause = orders.size() > 1 && orders.front().GetID() == CMD_WAIT && orders.front().GetNumParams() == 0;
	const Command& c = pause ? orders[1] : orders.front();
	f.any = true;
	f.reclaim = c.GetID() == CMD_RECLAIM;
	f.internal = c.IsInternalOrder();
	f.params = static_cast<int32_t>(c.GetNumParams());
	f.first = f.params > 0 ? c.GetParam(0) : 0.0f;
	for (const Command& q : Own(*u)) {
		f.patrol = f.patrol || q.GetID() == CMD_PATROL;
		f.guard = f.guard || q.GetID() == CMD_GUARD;
	}
	return f;
}

CB::FeatureFacts EngineWorld::Feature(int32_t feature) {
	CB::FeatureFacts f;
	const CFeature* o = featureHandler.GetFeature(feature);
	if (o == nullptr || o->deleteMe) return f;
	f.exists = true;
	f.prop = o->def->customParams.find("prop_class") != o->def->customParams.end();
	f.left = {o->resources.metal, o->resources.energy};
	f.maxima = {o->defResources.metal, o->defResources.energy};
	f.x = o->pos.x;
	f.z = o->pos.z;
	return f;
}

CB::Amounts EngineWorld::Stored(int32_t team) {
	static const Core::SimHost::EventBatch NONE;
	const SimContext context{gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NONE, false};
	return Economy::Stored(context, team);
}

CB::Amounts EngineWorld::Storage(int32_t team) {
	if (!teamHandler.IsValidTeam(team)) return {};
	const ::CTeam* t = teamHandler.Team(team);
	return {t->resStorage.metal, t->resStorage.energy};
}

float EngineWorld::TeamValue(int32_t team, CB::Param param) {
	if (!teamHandler.IsValidTeam(team)) return 0;
	const LuaRulesParams::Params& params = teamHandler.Team(team)->modParams;
	const auto it = params.find(ParamName(param));
	if (it == params.end()) return 0;
	const float* number = std::get_if<float>(&it->second.value);
	return number != nullptr ? *number : 0.0f;
}

// as Spring.GetUnitsInRectangle: the quadfield's answer, held to the rectangle by the unit's middle
void EngineWorld::Near(const Core::Placement::Rect& r, std::vector<CB::NearUnit>& out) {
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, float3(r.x1, 0, r.z1), float3(r.x2, 0, r.z2));
	for (const CUnit* u : *query.units) {
		const float3& p = u->midPos;
		if (p.x < r.x1 || p.x > r.x2 || p.z < r.z1 || p.z > r.z2) continue;
		out.push_back({u->unitDef->id, u->isDead, u->pos.x, u->pos.z});
	}
}

} // namespace KT1::BuildSteps
