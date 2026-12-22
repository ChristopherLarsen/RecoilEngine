/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: what the scout pass and the build buttons read from the engine and what they write, each as the
// Spring call of the replaced gadget does it (rts/Lua/LuaSyncedRead.cpp, LuaSyncedCtrl.cpp, LuaSyncedMoveCtrl.cpp). In
// check mode every write returns before it, after reporting what it would give the engine.

#include "EconomyRulesSystem.h"

#include <utility>

#include "Game/KT1/Core/EconomyRules/Report.h"
#include "Game/KT1/Host/Check.h"
#include "LuaInclude.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"

#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"

namespace KT1::EconomyRules {

namespace {

// the unit a write may reach
CUnit* Writable(bool checking, int unit) {
	return (!checking && Check::MayWrite()) ? unitHandler.GetUnit(unit) : nullptr;
}

} // namespace

bool ScoutWorld::Valid(CR::UnitId unit) { return unitHandler.GetUnit(unit) != nullptr; }

bool ScoutWorld::Position(CR::UnitId unit, CR::Point& out) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	out = {u->pos.x, u->pos.z};
	return true;
}

bool ScoutWorld::MoveWanted(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	const CFactoryCAI* factory = dynamic_cast<const CFactoryCAI*>(u->commandAI);
	const CCommandQueue& queue = factory != nullptr ? factory->newUnitCommands : u->commandAI->commandQue;
	if (queue.empty()) return false;
	const int id = queue.front().GetID();
	return id == CMD_MOVE || id == CMD_FIGHT || id == CMD_PATROL;
}

// as Spring.MoveCtrl.Enable and Disable
void ScoutWorld::Hold(CR::UnitId unit, bool on) {
	CR::ReportHold(unit, on, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	if (on) u->EnableScriptMoveType();    // KT1 lint: allow direct-write Writable asks the mode
	else u->DisableScriptMoveType();      // KT1 lint: allow direct-write Writable asks the mode
}

// as Spring.SetUnitRulesParam(u, "anm_deployed", on and 1 or 0): the parameter keeps its access (new: private)
void ScoutWorld::Deployed(CR::UnitId unit, bool on) {
	CR::ReportDeployed(unit, on, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	LuaRulesParams::Param& p = u->modParams["anm_deployed"];   // KT1 lint: allow direct-write Writable asks the mode
	p.value.emplace<float>(on ? 1.0f : 0.0f);
}

bool ButtonWorld::Builder(CR::UnitId unit, int& def, int& team) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || u->beingBuilt) return false;
	def = u->unitDef->id;
	team = u->team;
	return !Options(def).empty();
}

std::span<const int> ButtonWorld::Options(int def) {
	if (def < 0 || static_cast<size_t>(def) >= options.size()) return {};
	return options[def];
}

std::optional<float> ButtonWorld::Needed(CR::UnitId unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	const CR::Tech::DefTech* d = u != nullptr && tech != nullptr ? tech->Def(u->unitDef->id) : nullptr;
	if (d == nullptr || d->role != CR::Tech::Role::Secondary) return std::nullopt;
	constexpr float OWN = 100.0f;   // DESIGN: both tiers in one number
	return tech->Best(u->team, d->domain) * OWN + tech->BestOfFaction(u->team, d->domain);
}

std::optional<float> ButtonWorld::NeededFor(CR::UnitId unit, int option) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || tech == nullptr || tech->MayBuild(u->unitDef->id, option, u->team)) return std::nullopt;
	return tech->Tier(option);
}

// as restrictions[def] in the table the pass was handed
bool ButtonWorld::Restricted(int def) {
	if (lua == nullptr) return MatchOptionsApi::Restricted(def);
	lua_rawgeti(lua, restrictedAt, def);
	const bool restricted = lua_toboolean(lua, -1) != 0;
	lua_pop(lua, 1);
	return restricted;
}

void ButtonWorld::Looked(CR::UnitId unit, int def, int, const std::optional<float>& need) {
	CR::ReportLooked(unit, need, Reporter(checking));
	CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr || checking) return;
	if (debug && u->unitDef->id == def && u->unitDef->name.find("sfac") != std::string::npos) {
		const std::string wanted = need ? std::to_string(static_cast<int>(*need)) : "nil";
		LOG("[BLD] pass unit %d %s team %d need %s frozen %s descs %d", unit, u->unitDef->name.c_str(), u->team,
			wanted.c_str(), need ? "true" : "false", static_cast<int>(u->commandAI->GetPossibleCommands().size()));
	}
	if (!Check::MayWrite()) return;
	// as Spring.SetUnitRulesParam(u, "bld_needs_tier", need or 0, { public = true })
	LuaRulesParams::Param& p = u->modParams["bld_needs_tier"];   // KT1 lint: allow direct-write the mode is tested above
	p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_PUBLIC;
	p.value.emplace<float>(need.value_or(0.0f));
}

// as Spring.FindUnitCmdDesc(u, -option)
int ButtonWorld::Find(CR::UnitId unit, int option) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return CR::NONE;
	const auto& all = u->commandAI->GetPossibleCommands();
	for (size_t i = 0; i < all.size(); ++i) {
		if (all[i]->id == -option) return static_cast<int>(i);
	}
	return CR::NONE;
}

// the button's tooltip. In check mode Lua may have written its own over it by now: what Lua read is the input
std::string ButtonWorld::Tooltip(CR::UnitId unit, int index, int option) {
	if (checking) {
		const auto it = luaRead.find({unit, option});
		if (it != luaRead.end()) return it->second;
	}
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return {};
	const auto& all = u->commandAI->GetPossibleCommands();
	return (index >= 0 && static_cast<size_t>(index) < all.size()) ? all[index]->tooltip : std::string{};
}

// as Spring.EditUnitCmdDesc(u, index, { disabled = ..., tooltip = ... })
void ButtonWorld::Edit(CR::UnitId unit, int index, int option, CR::Reasons::Reason reason, const std::string& tooltip) {
	CR::ReportEdit(unit, option, reason, tooltip, Reporter(checking));
	CUnit* u = Writable(checking, unit);
	if (u == nullptr) return;
	const auto& all = u->commandAI->GetPossibleCommands();
	if (index < 0 || static_cast<size_t>(index) >= all.size()) return;
	SCommandDescription changed = *all[index];
	changed.disabled = reason != CR::Reasons::Reason::None;
	changed.tooltip = tooltip;
	u->commandAI->UpdateCommandDescription(index, std::move(changed));   // KT1 lint: allow direct-write Writable asks the mode
}

} // namespace KT1::EconomyRules
