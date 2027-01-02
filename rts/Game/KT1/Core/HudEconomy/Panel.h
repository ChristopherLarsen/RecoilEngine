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
	bool storeFull = false;
	bool empty = false;      // nothing to spend from the store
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

// PARITY: lua.nx2 lua/ui/game/economy.lua:240-275: with the Material store full and the rate not negative, the rate turns
// white and grey in turn, one step an update; after STEADY updates it stays white until the store is no longer full. A
// falling rate shows its own colour and does not start the count again.
struct FullFlash {
	static constexpr int STEADY = 100;   // PARITY economy.lua: the blink count gives up above 100
	LowFlash turn;
	int steps = 0;
	const char* Next(bool full, bool falling) {
		if (falling) return nullptr;
		if (!full) {
			steps = 0;
			return nullptr;
		}
		if (steps >= STEADY) return "#ffffff";
		++steps;
		return turn.Next(true);
	}
};

Readout Read(const Resource& resource, bool material, Level previous);
bool Empty(float store);
int WorkPercent(float share);
// 100 while there is any in store, else the share of what was asked that was granted; work is as slow as the scarcer resource
int BuildSpeed(const Readout& material, const Readout& power);
int Deficit(const Readout& power);   // the missing part, in percent; 0: none
std::string PlainInt(float value);
std::string SignedNet(float net);
// The card's figures, both looks: whole, commas from 1,000 up, never k or M (Christopher), held at 99,999,999 (the original's
// fmtnum, which writes no commas).
std::string Face(float value);            // 0 and up
std::string FaceNet(float net);           // always signed: "+0" at zero, as the original's "%+d"
// Which text size the card takes for what its two lines hold, in characters
enum class Size { Usual, Dense, Tight };
Size FaceSize(bool bulkhead, float most, size_t top, size_t low);
RateRole ShownRole(const Readout& row);   // the rate's colour: a rate that reads 0 is no loss while the store holds something
std::string OverlayRate(float net);
std::string ReclaimFigures(const std::string& rate, const std::string& total, bool storeFull);

} // namespace KT1::Core::HudEconomy

#endif
