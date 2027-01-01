/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUD_SCORE_ROWS_H
#define KT1_CORE_HUD_SCORE_ROWS_H

#include "Game/KT1/Core/Front/Catalog.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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

// PARITY:MR3 (lua/sim/score.lua:1, 100-165, 245-260): fifteen seconds after its defeat an army's score waits for the next pass of
// the thirty-second history, is taken once more there and never again. The two seconds the defeat may go unnoticed are left out.
constexpr int32_t CLOSE_WAIT_S = 15, CLOSE_PASS_S = 30, OPEN = 0;   // OPEN: no closing frame (a rules param not given reads 0)
constexpr const char* CLOSES = "mch_score_closes";                  // DESIGN: the team rules param that holds the closing frame
constexpr int32_t ClosingFrame(int32_t defeat, int32_t fps) {
	const int32_t pass = CLOSE_PASS_S * fps;
	return ((defeat + CLOSE_WAIT_S * fps) / pass + 1) * pass;
}
constexpr bool Closed(int32_t closes, int32_t frame) { return closes != OPEN && frame > closes; }
// the last history entry a closed score may show; frameOf(i) is entry i's frame. The running entry is never one
template<class F> size_t ClosedIndex(size_t count, int32_t closes, F&& frameOf) {
	size_t i = count < 2 ? 0 : count - 2;
	while (i > 0 && frameOf(i) > closes) --i;
	return i;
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

// PARITY: lua.nx2 lua/ui/game/score.lua MapSizeText: a side in km is its map units / 51.2, halves down; a map unit is
// 8 elmos, so a km is 409.6 elmos (ui-scan PAN-106)
inline int MapKm(float elmos) {
	constexpr float ELMOS_PER_KM = 409.6f;   // PARITY score.lua MapSizeText
	return static_cast<int>(std::ceil(elmos / ELMOS_PER_KM - 0.5f));
}
// the share rule in the few words the line has room for (our wording); DefeatRule is the tooltip's
inline std::string_view ShareRule(std::string_view mode) {
	if (mode == "keep") return "Units stay";
	if (mode == "until_death") return "Units destroyed";
	if (mode == "neutral" || mode == "civilian") return "Units go neutral";
	if (mode == "partial") return "Part to allies";
	if (mode == "killer") return "Units to killer";
	if (mode == "defect") return "Units to enemy";
	return "Units to allies";
}
// PARITY: lua.nx2 lua/ui/game/score.lua:464-550, 591-600: share rule, size and map name stand on the line
inline std::string MatchLine(std::string_view fall, std::string_view map, float width, float height) {
	std::string line = std::string(ShareRule(fall)) + " - " + std::to_string(MapKm(width)) + "x" + std::to_string(MapKm(height));
	if (!map.empty()) line += " - " + Front::ShortName(std::string(map));   // without the version: that stands in the replay and room details
	return line;
}
// what else the line's tooltip says
inline std::string MatchDetail(std::string_view gift, std::string_view fall, bool ranked) {
	const auto share = gift == "all" ? std::string_view("all units") : gift == "no_builders" ? std::string_view("no builders") : gift;
	return "gifts: " + std::string(share) + "  on defeat: " + std::string(DefeatRule(fall)) + (ranked ? "  ranked" : "  unranked");
}

// PARITY: lua.nx2 lua/ui/game/score.lua:663: a beaten army's swatch turns black and a skull takes its faction mark's place
// (ui-scan PAN-103). The skull is our own art (tools/ui/make_skull.py).
inline std::string RowMarks(bool dead, std::string_view swatch, std::string_view team, std::string_view badge) {
	std::string out = "<div class=\"sb-swatch\" style=\"background-color: " + std::string(dead ? "#000000" : swatch) + ";\"></div>";
	if (!dead) return out + std::string(badge);
	// DESIGN: the faction mark's box (UI/Front/ScoreReads.cpp Badge), so the name stays in its column
	return out + "<div class=\"sb-skull\" style=\"float: left; width: 18dp; height: 13dp; margin: 1dp 6dp 0dp 0dp; text-align: center;\">"
		+ "<img id=\"sb-skull-" + std::string(team) + "\" src=\"../../LuaUI/skin/img/skull.png\" style=\"width: 13dp; height: 13dp;\"/></div>";
}

} // namespace KT1::Core::HudScore

#endif
