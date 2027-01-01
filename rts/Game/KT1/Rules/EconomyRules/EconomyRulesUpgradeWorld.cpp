/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: what the upgrades read from the engine and what they write, each as the Spring call of
// eco_upgrade.lua does it (rts/Lua/LuaSyncedRead.cpp, LuaSyncedCtrl.cpp). In check mode every write returns before it,
// after reporting what it would give the engine.

#include "EconomyRulesSystem.h"

#include <algorithm>
#include <utility>

#include "Game/KT1/Core/Builders/AssistFocus.h"
#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1::EconomyRules {

namespace {

// in the order of CR::Upgrade::Param
const char* const PARAM_NAMES[] = {"eco_upgrade_state", "eco_upgrade_ahead", "eco_upgrade_progress"};

constexpr int MASS = 0;

SimContext Context() {
	static const Core::SimHost::EventBatch NO_EVENTS;
	return {gs->frameNum, Core::SimHost::Phase::FrameStart, {}, NO_EVENTS, false};
}

// the unit a write may reach
CUnit* Writable(bool checking, int unit) {
	return (!checking && Check::MayWrite()) ? unitHandler.GetUnit(unit) : nullptr;
}

} // namespace

bool UpgradeWorld::Alive(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr && !u->isDead;
}

int UpgradeWorld::Def(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->unitDef->id : CR::NONE;
}

int UpgradeWorld::Team(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->team : CR::NONE;
}

bool UpgradeWorld::Built(CR::UnitId unit, float& progress) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	progress = u->buildProgress;
	return true;
}

bool UpgradeWorld::Producing(CR::UnitId unit) {
	const CFactory* f = dynamic_cast<const CFactory*>(unitHandler.GetUnit(unit));
	return f != nullptr && f->curBuild != nullptr && f->curBuild->beingBuilt;
}

bool UpgradeWorld::Position(CR::UnitId unit, CR::Point& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	out = {u->pos.x, u->pos.z};
	return true;
}

float UpgradeWorld::Radius(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->radius : 0.0f;
}

float UpgradeWorld::Side(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->unitDef->kt1ReachSide : 0.0f;
}

void UpgradeWorld::Discount(CR::UnitId unit, float& mass, float& energy) { Economy::DiscountBuild(unit, mass, energy); }

// as Spring.GetUnitsInCylinder: the quadfield's answer, held to the circle by the unit's middle; fake contacts are left
// out, as the game's Spring table leaves them out
void UpgradeWorld::Near(const CR::Point& at, float radius, std::vector<CR::UnitId>& out) {
	const float3 mins(at.x - radius, 0.0f, at.z - radius);
	const float3 maxs(at.x + radius, 0.0f, at.z + radius);
	const float radSqr = radius * radius;
	QuadFieldQuery query;
	quadField.GetUnitsExact(query, mins, maxs);
	for (const CUnit* u : *query.units) {
		if (Fakes::Is(u) || !(u->midPos.SqDistance2D(float3(at.x, 0.0f, at.z)) <= radSqr)) continue;
		out.push_back(u->id);
	}
}

bool UpgradeWorld::Allied(int team, int other) {
	return teamHandler.IsValidTeam(team) && teamHandler.IsValidTeam(other) && teamHandler.AlliedTeams(team, other);
}

// A factory's rally orders belong to its output. They cannot lend the factory's rate to an upgrade.
bool UpgradeWorld::Guards(CR::UnitId builder, CR::UnitId target, int look) {
	const CUnit* u = unitHandler.GetUnit(builder);
	if (u == nullptr || u->GetTransporter() != nullptr || !u->unitDef->IsBuilderUnit()) return false;
	if (dynamic_cast<const CFactoryCAI*>(u->commandAI) != nullptr) return false;
	const auto& orders = u->commandAI->commandQue;
	// SPC-008 v3: a station's drone helps by the work it was given: the engine ends a repair of a healthy unit at once
	if (Core::Builders::AssistsUpgrade(orders, target, AbilitiesApi::Mends(builder, target), CMD_GUARD, CMD_MOVE, CMD_REPAIR)) return true;
	return Core::Builders::ActiveGuard(orders, look, CMD_GUARD, CMD_MOVE) == target;
}

int UpgradeWorld::Frame() { return gs->frameNum; }

// as Spring.SetUnitRulesParam(u, name, value): the parameter keeps its access (new: private)
void UpgradeWorld::State(CR::UnitId unit, CR::Upgrade::Param param, float value) {
	CR::ReportUpgradeParam(unit, static_cast<int>(param), value, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	LuaRulesParams::Param& p = u->modParams[PARAM_NAMES[static_cast<size_t>(param)]];   // KT1 lint: allow direct-write Writable asks the mode
	p.value.emplace<float>(value);
}

// as GG.Eco.SetProductionOff(u, false) and GG.Eco.SetWorkSuspended(u, suspended) with the engine economy on
void UpgradeWorld::Suspend(CR::UnitId unit, bool suspended) {
	CR::ReportUpgradeParam(unit, CR::PARAM_SUSPENDED, suspended ? 1.0f : 0.0f, Reporter(checking));
	if (checking || !Check::MayWrite()) return;
	const SimContext context = Context();
	Economy::SetProductionOff(context, unit, false);
	Economy::SetWorkSuspended(context, unit, suspended);
}

// the whole queue, before an immediate upgrade (10-082): a handled upgrade is refused to the engine, so the engine's
// queue-flush never runs; the stop is given directly, as Spring.GiveOrderToUnit(u, CMD.STOP, {}, 0) does it
void UpgradeWorld::Clear(CR::UnitId unit) {
	CR::ReportClear(unit, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	u->commandAI->GiveCommand(::Command(CMD_STOP), -1, true, true);   // KT1 lint: allow direct-write Writable asks the mode
}

void UpgradeWorld::AddUpkeep(CR::UnitId unit, float energyPerSecond) {
	CR::ReportUpkeep(unit, energyPerSecond, Reporter(checking));
	if (checking || !Check::MayWrite()) return;
	Economy::AddUpkeep(Context(), unit, {0.0f, energyPerSecond});
}

void UpgradeWorld::Started(CR::UnitId unit, const CR::Upgrade::Task& task) {
	CR::ReportStarted(unit, task, Reporter(checking));
}

void UpgradeWorld::Offer(CR::UnitId unit, int target) {
	auto* u = Writable(checking, unit);
	auto* factory = u != nullptr ? dynamic_cast<CFactoryCAI*>(u->commandAI) : nullptr;
	if (factory != nullptr) factory->OfferUpgrade(target != CR::NONE ? unitDefHandler->GetUnitDefByID(target) : nullptr);
}

void UpgradeWorld::Chained(CR::UnitId unit, float step) { CR::ReportChain(unit, step, Reporter(checking)); }

void UpgradeWorld::ReadStores(int team) {
	if (!teamHandler.IsValidTeam(team)) return;
	const ::CTeam* t = teamHandler.Team(team);
	stores[team] = {t->res.metal, t->resStorage.metal, t->res.energy, t->resStorage.energy};
}

// in check mode the Lua has written the stores by the time the shadow asks: what ReadStores took before is the answer
bool UpgradeWorld::Store(int team, int resource, float& stored, float& storage) {
	if (!teamHandler.IsValidTeam(team)) return false;
	if (checking) {
		const auto it = stores.find(team);
		if (it != stores.end()) {
			stored = it->second[resource == MASS ? 0 : 2];
			storage = it->second[resource == MASS ? 1 : 3];   // DESIGN: ReadStores' order
			return true;
		}
	}
	const ::CTeam* t = teamHandler.Team(team);
	stored = resource == MASS ? t->res.metal : t->res.energy;
	storage = resource == MASS ? t->resStorage.metal : t->resStorage.energy;
	return true;
}

// as Spring.SetTeamResource(team, "m" or "e", value)
void UpgradeWorld::SetStore(int team, int resource, float value) {
	CR::ReportUpgradeStore(team, resource, value, Reporter(checking));
	if (checking || !Check::MayWrite() || !teamHandler.IsValidTeam(team)) return;
	::CTeam* t = teamHandler.Team(team);
	const float asked = std::max(0.0f, value);
	if (resource == MASS) t->res.metal = std::min(t->resStorage.metal, asked);    // KT1 lint: allow direct-write the mode is tested above
	else t->res.energy = std::min(t->resStorage.energy, asked);                   // KT1 lint: allow direct-write the mode is tested above
}

// as Spring.InsertUnitCmdDesc(u, { id, type = CMDTYPE.ICON, name, action, tooltip })
void UpgradeWorld::Button(CR::UnitId unit, int command, const std::string& name, const std::string& action,
	const std::string& tooltip) {
	CR::ReportButton(unit, command, tooltip, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	SCommandDescription d;
	d.id = command;
	d.type = CMDTYPE_ICON;
	d.name = name;
	d.action = action;
	d.tooltip = tooltip;
	u->commandAI->InsertCommandDescription(-1u, std::move(d));   // KT1 lint: allow direct-write,number-label Writable asks the mode; behind the last
}

} // namespace KT1::EconomyRules
