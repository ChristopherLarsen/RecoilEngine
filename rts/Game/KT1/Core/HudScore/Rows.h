/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_SCORE_ROWS_H
#define KT1_CORE_HUD_SCORE_ROWS_H

#include "Game/KT1/Core/HudEconomy/Panel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudScore {

enum class Mode { Income, Net, Stored };

// REQ UI-GAP-020 (A, F): the observer row; the speed slider and its readout stand in it in a replay only
struct ObserverLine { float height; bool slider; };
inline ObserverLine ObserverLineOf(bool replay, float liveHeight, float replayHeight) {
	return {replay ? replayHeight : liveHeight, replay};
}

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
	// CTeam::GetCurrentStats writes to the last entry between archived snapshots.
	return count == 0 ? 0 : count - 1;
}

// UI-366..368: publishing a score does not publish an enemy's economy or unit count.
struct Disclosure {
	bool score, economy, details;
};
inline Disclosure VisibleStats(bool allied, bool observer, bool gameOver, bool scoresOn, bool armyScore = true) {
	return {(scoresOn && armyScore) || observer || gameOver, allied || observer, allied || observer || gameOver};
}
inline bool Before(int team, bool ally, int other, bool otherAlly, bool observer) {
	return observer || ally == otherAlly ? team < other : ally;
}
inline Mode DisplayMode(Mode selected, bool hoveringResources) {
	return hoveringResources ? Mode::Stored : selected;
}
inline std::string_view DefeatRule(std::string_view mode) {
	if (mode == "keep") return "kept, then destroyed";
	if (mode == "until_death") return "destroyed after delay";
	if (mode == "neutral" || mode == "civilian") return "neutral";
	if (mode == "partial") return "structures and builders to allies";
	if (mode == "killer") return "to killer";
	if (mode == "defect") return "to enemy";
	return "to allies";
}
inline std::string_view Outcome(bool ended, bool draw, bool won, bool dead) {
	if (ended) return draw ? "Draw" : won ? "Won" : "Lost";
	return dead ? "Defeated" : "Playing";
}
// The opening restrictions start together. Their clocks use different units.
// Announce the end only once both the movement radius and truce have expired.
inline float NoRushSeconds(float protectedMinutes, float truceSeconds) {
	const float area = std::isfinite(protectedMinutes) ? protectedMinutes * 60.0f : 0.0f;
	return std::max({0.0f, area, std::isfinite(truceSeconds) ? truceSeconds : 0.0f});
}

// UI-331, UI-365: announce a transition only when this game had a countdown.
struct TruceClock {
	int left = 0;
	bool announced = false;
	bool Update(float duration, float elapsed) {
		const bool wasRunning = left > 0;
		const double remaining = std::ceil(static_cast<double>(duration) - elapsed);
		left = remaining > 0 && remaining <= std::numeric_limits<int>::max() ? static_cast<int>(remaining) : 0;
		if (!wasRunning || left > 0 || announced) return false;
		announced = true;
		return true;
	}
};

inline std::optional<float> Score(const std::optional<Stats>& stats, const Totals& t, const ScoreValues& v) {
	if (!stats || !(v.energyCoefficient > 0.0f)) return std::nullopt;
	// REQ SCO-001 v1, identical grouping to Lua score_line.lua.
	const float spending = (stats->metalUsed + stats->energyUsed / v.energyCoefficient) * v.partWeight;
	const float fighting = ((t.massDestroyed - t.massLost - t.kills * v.killMassOffset)
		+ (t.energyDestroyed - t.energyLost - t.kills * v.killEnergyOffset) / v.energyCoefficient) * v.partWeight;
	return std::floor(spending + std::max(0.0f, fighting) + t.kills * v.killBonus);
}

inline std::optional<float> Figure(const HudEconomy::Resource& resource, Mode mode) {
	if (!resource.store) return std::nullopt;
	if (mode == Mode::Stored) return resource.store;
	if (mode == Mode::Income) return resource.income;
	// PARITY: lua.nx2 lua/sim/score.lua:117-135: the balance is income without reclaim, less what was consumed. The counter
	// sums what the economy granted (faf-re src/moho/sim/CEconomy.cpp:442-456, 546-547), at an empty store too, not what was asked
	return resource.income - resource.granted.value_or(0.0f);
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
