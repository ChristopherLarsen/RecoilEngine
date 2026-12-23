/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_HUDECONOMY_PANEL_H
#define KT1_CORE_HUDECONOMY_PANEL_H

#include <optional>
#include <string>

namespace KT1::Core::HudEconomy {

enum class Level { Clear, Caution, Alert, Full };
enum class RateRole { Healthy, Caution, Alert };

struct Resource {
	std::optional<float> store;
	float capacity = 0.0f;
	std::optional<float> request;
	std::optional<float> granted;
	float income = 0.0f;
	float reclaim = 0.0f;
	float reclaimed = 0.0f;
	float fullReclaimers = 0.0f;
};

struct Readout {
	float store = 0.0f;
	float capacity = 0.0f;
	float income = 0.0f;
	float reclaim = 0.0f;
	float spend = 0.0f;
	float net = 0.0f;
	float efficiency = 1.0f;
	bool requested = false;
	float fill = 0.0f;
	float balanceIn = 0.0f;
	float balanceOut = 0.0f;
	Level warning = Level::Clear;
	Level status = Level::Clear;
	RateRole rateRole = RateRole::Healthy;
	bool lowFlash = false;   // Power below the warning store and falling: the rate flashes
	std::optional<float> limiting;
	std::optional<std::string> eta;
	bool showEta = true;
	std::string word;
};

// PARITY: lua.nx2 lua/ui/game/economy.lua:282-303: the low Power rate turns white and grey in turn, one step an update
struct LowFlash {
	bool grey = true;
	// this update's colour; null: the rate's own
	const char* Next(bool flashing) {
		if (!flashing) return nullptr;
		grey = !grey;
		return grey ? "#404040" : "#ffffff";
	}
};

Readout Read(const Resource& resource, bool material, Level previous);
int WorkPercent(float share);
std::string PlainInt(float value);
std::string SignedNet(float net);
std::string OverlayRate(float net);
std::string ReclaimFigures(const std::string& rate, const std::string& total, bool storeFull);

} // namespace KT1::Core::HudEconomy

#endif
