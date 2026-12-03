/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_SCORE_ROWS_H
#define KT1_CORE_HUD_SCORE_ROWS_H

#include "Game/KT1/Core/HudEconomy/Panel.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudScore {

enum class Mode { Income, Net, Stored };

struct ScoreValues {
	float partWeight;
	float energyCoefficient;
	float killMassOffset;
	float killEnergyOffset;
	float killBonus;
};

struct Stats {
	float metalUsed;
	float energyUsed;
	int unitsKilled;
	int unitsDied;
};

struct Totals {
	float massDestroyed = 0;
	float massLost = 0;
	float energyDestroyed = 0;
	float energyLost = 0;
	float kills = 0;
};

inline size_t StatsIndex(size_t count) {
	// DESIGN: hud_score's first GetTeamStatsHistory(team, n-1, n-1) uses a 1-based API
	// and clamps a single entry to the first slot. Use only for a nonempty history.
	return count < 2 ? 0 : count - 2;
}

inline std::optional<float> Score(const std::optional<Stats>& stats, const Totals& t, const ScoreValues& v) {
	if (!stats) return std::nullopt;
	// REQ SCO-001 v1, identical grouping to Lua score_line.lua.
	const float spending = (stats->metalUsed + stats->energyUsed / v.energyCoefficient) * v.partWeight;
	const float fighting = ((t.massDestroyed - t.massLost - t.kills * v.killMassOffset)
		+ (t.energyDestroyed - t.energyLost - t.kills * v.killEnergyOffset) / v.energyCoefficient) * v.partWeight;
	return std::floor(spending + std::max(0.0f, fighting) + t.kills * v.killBonus);
}

inline std::optional<float> Figure(const HudEconomy::Resource& resource, Mode mode, bool material) {
	if (!resource.store) return std::nullopt;
	if (mode == Mode::Stored) return resource.store;
	if (mode == Mode::Income) return resource.income;
	// Use the same granted/requested spending and reclaim calculation as the native economy panel.
	return HudEconomy::Read(resource, material, HudEconomy::Level::Clear).net;
}

inline std::string MatchLine(std::string_view gift, std::string_view map, float width, float height, bool ranked) {
	// DESIGN: one map unit is 512 elmos in score_line.lua.
	const auto span = [](float n) { return std::to_string(static_cast<int>(std::floor(n / 512.0f + 0.5f))); };
	const auto share = gift == "all" ? "all units" : gift == "no_builders" ? "no builders" : gift;
	return "share: " + std::string(share) + "  " + span(width) + "x" + span(height) + "  " + std::string(map)
		+ (ranked ? "  ranked" : "  unranked");
}

} // namespace KT1::Core::HudScore

#endif
