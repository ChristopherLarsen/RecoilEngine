/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: what the cancel and decay passes read from the engine and what they write, each as the Spring call of
// eco_cancel.lua does it (rts/Lua/LuaSyncedRead.cpp, LuaSyncedCtrl.cpp). In check mode every write returns before it,
// after reporting what it would give the engine; the removal of a unit is the Lua's then.

#include "EconomyRulesSystem.h"

#include <algorithm>

#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/Fakes.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1::EconomyRules {

namespace {

constexpr int MASS = 0;
constexpr int PUBLIC_PARAM = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_PUBLIC;

} // namespace

bool CancelWorld::Valid(CR::UnitId unit) { return unitHandler.GetUnit(unit) != nullptr; }

int CancelWorld::Def(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->unitDef->id : CR::NONE;
}

int CancelWorld::Team(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr ? u->team : CR::NONE;
}

bool CancelWorld::BeingBuilt(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u != nullptr && u->beingBuilt;
}

bool CancelWorld::Read(CR::UnitId unit, CR::Cancel::Health& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	out = {u->health, u->maxHealth, u->buildProgress};
	return true;
}

// as Spring.GetUnitIsBuilding
CR::UnitId CancelWorld::Building(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CBuilder* builder = dynamic_cast<const CBuilder*>(u);
	if (builder != nullptr && builder->curBuild != nullptr) return builder->curBuild->id;
	const CFactory* factory = dynamic_cast<const CFactory*>(u);
	if (factory != nullptr && factory->curBuild != nullptr) return factory->curBuild->id;
	return CR::NONE;
}

// the command's entries in Spring.GetFactoryCommands(u, -1)
int CancelWorld::Queued(CR::UnitId unit, int command) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CFactoryCAI* factory = u != nullptr ? dynamic_cast<const CFactoryCAI*>(u->commandAI) : nullptr;
	if (factory == nullptr) return 0;
	int count = 0;
	for (const ::Command& c : factory->commandQue) count += c.GetID() == command ? 1 : 0;
	return count;
}

int CancelWorld::Frame() { return gs->frameNum; }

// as the game's Spring.GetAllUnits: fake contacts left out
void CancelWorld::AllUnits(std::vector<CR::UnitId>& out) {
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (!Fakes::Is(u)) out.push_back(u->id);
	}
}

// as Spring.DestroyUnit(u, false, true)
void CancelWorld::Destroy(CR::UnitId unit) {
	if (checking || !Check::MayWrite()) return;
	CUnit* u = unitHandler.GetUnit(unit);
	if (u != nullptr)
		u->ForcedKillUnit(nullptr, false, true, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write the mode is tested above
}

// as Spring.SetUnitHealth(u, { health = health, build = build })
void CancelWorld::Decay(CR::UnitId unit, float health, float build) {
	CR::ReportDecay(unit, health, build, Reporter(checking));
	if (checking || !Check::MayWrite()) return;
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return;
	u->health = std::min(u->maxHealth, health);                          // KT1 lint: allow direct-write the mode is tested above
	if ((u->buildProgress = build) >= 1.0f) u->FinishedBuilding(false);   // KT1 lint: allow direct-write the mode is tested above
	else u->TurnIntoNanoframe();
}

bool CancelWorld::Store(int team, int resource, float& stored, float& storage) {
	if (!teamHandler.IsValidTeam(team)) return false;
	const ::CTeam* t = teamHandler.Team(team);
	stored = resource == MASS ? t->res.metal : t->res.energy;
	storage = resource == MASS ? t->resStorage.metal : t->resStorage.energy;
	return true;
}

// as Spring.SetTeamResource(team, "m" or "e", value)
void CancelWorld::SetStore(int team, int resource, float value) {
	CR::ReportRefundStore(team, resource, value, Reporter(checking));
	if (checking || !Check::MayWrite() || !teamHandler.IsValidTeam(team)) return;
	::CTeam* t = teamHandler.Team(team);
	const float asked = std::max(0.0f, value);
	if (resource == MASS) t->res.metal = std::min(t->resStorage.metal, asked);    // KT1 lint: allow direct-write the mode is tested above
	else t->res.energy = std::min(t->resStorage.energy, asked);                   // KT1 lint: allow direct-write the mode is tested above
}

// as Spring.SetTeamRulesParam(team, name, total, { public = true }), mass then energy
void CancelWorld::Total(int team, const CR::Cancel::Refunded& total) {
	CR::ReportRefunded(team, total, Reporter(checking));
	if (checking || !Check::MayWrite() || !teamHandler.IsValidTeam(team)) return;
	const auto write = [team](const char* name, float value) {
		LuaRulesParams::Param& p = teamHandler.Team(team)->modParams[name];   // KT1 lint: allow direct-write asked by the caller
		p.los = PUBLIC_PARAM;
		p.value.emplace<float>(value);
	};
	write("bld_refunded_m", total.m);
	write("bld_refunded_e", total.e);
}

} // namespace KT1::EconomyRules
