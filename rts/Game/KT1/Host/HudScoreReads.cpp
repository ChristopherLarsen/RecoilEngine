/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudScoreReads.h"

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/Game.h"
#include "Game/GlobalUnsynced.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/EventClient.h"

namespace KT1 {
namespace {

namespace Score = Core::HudScore;

std::optional<float> Param(const CTeam& team, int mask, const char* key) {
	const auto found = team.modParams.find(key);
	if (found == team.modParams.end() || !(found->second.los & mask)) return std::nullopt;
	const auto* number = std::get_if<float>(&found->second.value);
	return number == nullptr ? std::nullopt : std::optional<float>(*number);
}

std::string TeamName(const CTeam& team) {
	const auto& ais = skirmishAIHandler.GetSkirmishAIsInTeam(team.teamNum);
	if (!ais.empty()) {
		if (const auto* ai = skirmishAIHandler.GetSkirmishAI(ais.front())) return ai->name;
	}
	const int leader = team.GetLeader();
	if (playerHandler.IsValidPlayer(leader)) {
		if (const auto* player = playerHandler.Player(leader)) return player->name;
	}
	return "Army " + std::to_string(team.teamNum);
}

float TeamCount(lua_State* L, int team, bool allied) {
	const int readAlly = CLuaHandle::GetHandleReadAllyTeam(L);
	if (readAlly == CEventClient::NoAccessTeam) return 0.0f;
	if (allied) return unitHandler.NumUnitsByTeam(team);
	if (readAlly < 0) return 0.0f;
	float count = 0.0f;
	for (const auto* unit: unitHandler.GetUnitsByTeam(team))
		count += LuaUtils::IsUnitVisible(L, unit);
	return count;
}

Core::HudEconomy::Resource Resource(const CTeam& team, int mask, bool material, bool readable, Score::Mode mode) {
	Core::HudEconomy::Resource out;
	if (!readable) return out;
	out.store = material ? team.res.metal : team.res.energy;
	if (mode == Score::Mode::Stored) return out;
	out.income = Param(team, mask, material ? "eco_income_m" : "eco_income_e").value_or(0);
	if (mode == Score::Mode::Income) return out;
	out.capacity = material ? team.resStorage.metal : team.resStorage.energy;
	out.reclaim = Param(team, mask, material ? "reclaim_rate_m" : "reclaim_rate_e").value_or(0);
	out.granted = Param(team, mask, material ? "eco_granted_m" : "eco_granted_e");
	out.request = Param(team, mask, material ? "eco_request_m" : "eco_request_e");
	return out;
}

} // namespace

std::optional<HudScoreView> ReadHudScore(lua_State* L, Score::Mode mode, bool score, bool observer, bool originalColours) {
	if (gu == nullptr || gs == nullptr || game == nullptr) return std::nullopt;

	HudScoreView out;
	out.playerTeam = gu->myTeam;
	const bool gameOver = game->IsGameOver();
	const int gaia = gs->useLuaGaia ? teamHandler.GaiaTeamID() : -1;
	for (int id = 0; id < teamHandler.ActiveTeams(); ++id) {
		const auto* team = teamHandler.Team(id);
		if (team == nullptr) continue;

		const bool ally = teamHandler.IsValidTeam(gu->myTeam) && teamHandler.AlliedTeams(gu->myTeam, id) && teamHandler.AlliedTeams(id, gu->myTeam);
		const bool readable = LuaUtils::IsAlliedTeam(L, id);
		const bool armyScore = Param(*team, LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK, "st_show_score").value_or(1) != 0;
		const auto access = Score::VisibleStats(ally, observer, gameOver, score, armyScore);
		// UI-367: observer economy stays visible while viewing a particular army.
		// Split ally teams share allied parameters, never the private mask.
		const int mask = readable || observer ? LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK : LuaRulesParams::RULESPARAMLOS_ALLIED_MASK;
		const auto count = access.economy ? Param(*team, mask, "mch_count") : std::nullopt;
		if (id == out.playerTeam) {
			out.count = count ? *count : TeamCount(L, id, readable);
			out.cap = Param(*team, mask, "mch_cap");
		}
		if (id == gaia) continue;

		auto& row = out.rows.emplace_back();
		row.team = id;
		row.ally = ally;
		row.dead = team->isDead;
		for (size_t channel = 0; channel < row.color.size(); ++channel) {
			// DESIGN: stock GetTeamColor returns byte / 255.0f and Lua floors the rescaled channel.
			const float normalized = (originalColours ? team->origColor[channel] : team->color[channel]) / 255.0f;
			row.color[channel] = static_cast<unsigned>(std::floor(normalized * 255.0f)); // DESIGN: Lua rescales to RGB bytes
		}
		row.name = TeamName(*team);
		if (const auto* side = team->GetSideName()) row.side = side;
		row.count = count;
		row.resources = {Resource(*team, mask, true, access.economy, mode), Resource(*team, mask, false, access.economy, mode)};
		const auto& history = team->statHistory;
		// PARITY (18-104, sim/score.lua): with the score option on every army's score shows live, an enemy's too; with it off
		// every score is withheld from a player (own and allies' too) until the game ends; observers and replays see all
		if (access.score && !history.empty()) {
			const auto closes = static_cast<int32_t>(Param(*team, LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK, Score::CLOSES).value_or(0));
			const auto& stats = history[Score::Closed(closes, gs->frameNum)   // PARITY:MR3
				? Score::ClosedIndex(history.size(), closes, [&history](size_t i) { return history[i].frame; }) : Score::StatsIndex(history.size())];
			row.stats = Score::Stats{stats.metalUsed, stats.energyUsed, stats.unitsKilled, stats.unitsDied};
		}
		if (row.stats) {
			const int scoreMask = mask | LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK;
			row.totals = {Param(*team, scoreMask, "mch_score_md").value_or(0), Param(*team, scoreMask, "mch_score_ml").value_or(0),
				Param(*team, scoreMask, "mch_score_ed").value_or(0), Param(*team, scoreMask, "mch_score_el").value_or(0),
				Param(*team, scoreMask, "mch_score_kills").value_or(0)};
		}
	}
	std::sort(out.rows.begin(), out.rows.end(), [observer](const auto& a, const auto& b) {
		return Score::Before(a.team, a.ally, b.team, b.ally, observer);
	});
	return out;
}

} // namespace KT1
