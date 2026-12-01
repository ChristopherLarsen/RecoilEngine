/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudEconomyReads.h"

#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"

namespace KT1 {
namespace {

std::optional<float> ReadParam(const CTeam& team, int mask, const char* key) {
	const auto it = team.modParams.find(key);
	if (it == team.modParams.end() || !(it->second.los & mask)) return std::nullopt;
	// These keys are numeric in the economy rule.
	if (const auto* value = std::get_if<float>(&it->second.value)) return *value;
	return std::nullopt;
}

} // namespace

std::optional<ViewedHudEconomy> ReadViewedHudEconomy(lua_State* ui) {
	if (gu == nullptr || !teamHandler.IsValidTeam(gu->myTeam)) return std::nullopt;
	const CTeam& team = *teamHandler.Team(gu->myTeam);
	ViewedHudEconomy view;
	view.hidden = (gu->spectating || (gameSetup != nullptr && gameSetup->hostDemo)) && gu->spectatingFullView;
	const bool readsStore = LuaUtils::IsAlliedTeam(ui, team.teamNum);
	int mask = 0;
	if (game != nullptr) {
		mask = LuaRulesParams::RULESPARAMLOS_PUBLIC;
		if (readsStore || game->IsGameOver()) {
			mask = LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK;
		} else if (teamHandler.AlliedTeams(team.teamNum, CLuaHandle::GetHandleReadTeam(ui))) {
			mask = LuaRulesParams::RULESPARAMLOS_ALLIED_MASK;
		}
	}
	auto& material = view.resources[0];
	auto& power = view.resources[1];
	if (readsStore) {
		material.store = team.res.metal;
		material.capacity = team.resStorage.metal;
		power.store = team.res.energy;
		power.capacity = team.resStorage.energy;
	}
	material.request = ReadParam(team, mask, "eco_request_m");
	material.granted = ReadParam(team, mask, "eco_granted_m");
	material.income = ReadParam(team, mask, "eco_income_m").value_or(0.0f);
	material.reclaim = ReadParam(team, mask, "reclaim_rate_m").value_or(0.0f);
	material.reclaimed = ReadParam(team, mask, "reclaim_total_m").value_or(0.0f);
	material.fullReclaimers = ReadParam(team, mask, "reclaim_full_m").value_or(0.0f);
	power.request = ReadParam(team, mask, "eco_request_e");
	power.granted = ReadParam(team, mask, "eco_granted_e");
	power.income = ReadParam(team, mask, "eco_income_e").value_or(0.0f);
	power.reclaim = ReadParam(team, mask, "reclaim_rate_e").value_or(0.0f);
	power.reclaimed = ReadParam(team, mask, "reclaim_total_e").value_or(0.0f);
	return view;
}

} // namespace KT1
