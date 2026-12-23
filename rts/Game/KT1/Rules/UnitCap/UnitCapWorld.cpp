/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "UnitCapWorld.h"

#include "Game/KT1/Core/HudScore/Rows.h"
#include "Game/KT1/Host/Check.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::UnitCapWorld {
namespace {

// Match the Lua's and/or expression, including the fallback for a factory def without a factory CAI.
size_t QueueLength(const CUnit& unit) {
	const auto* cai = unit.commandAI;
	const auto* factory = dynamic_cast<const CFactoryCAI*>(cai);
	if (unit.unitDef->IsFactoryUnit() || factory == nullptr) return cai->commandQue.size();
	return factory->newUnitCommands.size();
}

} // namespace

void PublishTeam(int team, const char* key, float value) {
	if (!Check::MayWrite() || !teamHandler.IsValidTeam(team)) return;
	auto& param = teamHandler.Team(team)->modParams[key];   // as Spring.SetTeamRulesParam(..., { allied = true })
	param.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
	param.value.emplace<float>(value);
}

float ScoreValue(int team, const char* key) {
	if (!teamHandler.IsValidTeam(team)) return 0;
	const auto& params = teamHandler.Team(team)->modParams;
	const auto it = params.find(key);
	if (it == params.end()) return 0;
	const auto* number = std::get_if<float>(&it->second.value);
	return number == nullptr ? 0.0f : *number;
}

bool ScoreClosed(int team) {
	return Core::HudScore::Closed(static_cast<int32_t>(ScoreValue(team, Core::HudScore::CLOSES)), gs->GetLuaSimFrame());
}

void WaitFlag(int producer, int value) {
	if (!Check::MayWrite()) return;
	auto* unit = unitHandler.GetUnit(producer);
	if (unit != nullptr) unit->modParams["mch_cap_wait"].value.emplace<float>(value);   // keep access (private when new)
}

int WaitFlagOf(int producer) {
	const auto* unit = unitHandler.GetUnit(producer);
	if (unit == nullptr) return 0;
	const auto it = unit->modParams.find("mch_cap_wait");
	if (it == unit->modParams.end()) return 0;
	const auto* v = std::get_if<float>(&it->second.value);
	return v == nullptr ? 0 : static_cast<int>(*v);
}

bool MobileBuilder(int producer) {
	const auto* unit = unitHandler.GetUnit(producer);
	return unit != nullptr && unit->unitDef->IsBuilderUnit() && !unit->unitDef->IsFactoryUnit();
}

void Restore(int producer, const Core::UnitCap::Wait& wait) {
	if (!Check::MayWrite()) return;
	auto* unit = unitHandler.GetUnit(producer);
	if (unit == nullptr) return;
	const size_t before = QueueLength(*unit);
	::Command insert(CMD_INSERT, 0);
	insert.PushParam(0);   // REQ MCH-003 R3: put the refused order at the front
	insert.PushParam(-wait.def);
	insert.PushParam(0);   // original order options
	if (wait.hasPos) {
		insert.PushPos({wait.x, wait.y, wait.z});
		insert.PushParam(wait.facing);
	}
	unit->commandAI->GiveCommand(insert, -1, true, true);   // KT1 lint: allow direct-write the Lua's order entry, guarded by MayWrite
	unit = unitHandler.GetUnit(producer);
	if (unit == nullptr || QueueLength(*unit) > before) return;

	// a mobile builder's plain order would replace the orders it has by now (an earlier refused one just put back, or new ones)
	const bool queued = unit->unitDef->IsFactoryUnit() || unit->commandAI->commandQue.empty();
	::Command append(-wait.def, queued ? 0 : SHIFT_KEY);
	if (wait.hasPos) {
		append.PushPos({wait.x, wait.y, wait.z});
		append.PushParam(wait.facing);
	}
	unit->commandAI->GiveCommand(append, -1, true, true);   // KT1 lint: allow direct-write the Lua's order entry, guarded by MayWrite
}

bool LuaAllied(int from, int to) {
	return teamHandler.IsValidTeam(from) && teamHandler.IsValidTeam(to) && teamHandler.AlliedTeams(to, from);
}

} // namespace KT1::UnitCapWorld
