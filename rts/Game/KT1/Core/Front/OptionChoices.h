/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 options: the states of the multi-state option rows (audit-options-menu), read from a profile value's text.
// "true" and "false" are the older on/off rows' values. No engine include.

#ifndef KT1_CORE_FRONT_OPTION_CHOICES_H
#define KT1_CORE_FRONT_OPTION_CHOICES_H

#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::Front {

// PARITY: assist to unpause: off, only upgradeable extractors and radars, on
enum class Unpause { Off, ExtractorsAndRadars, On };
inline Unpause UnpauseChoice(const std::string& v) {
	if (v == "On" || v == "true") return Unpause::On;
	return v == "ExtractorsAndRadars" ? Unpause::ExtractorsAndRadars : Unpause::Off;
}
inline bool UnpauseAllowed(Unpause c, bool extractorOrRadar) {
	return c == Unpause::On || (c == Unpause::ExtractorsAndRadars && extractorOrRadar);
}

// PARITY: assist to copy an engineer's queue: off, engineers, engineers and the assisted one added to the selection
enum class CopyQueue { Off, Engineers, EngineersAddToSelection };
inline CopyQueue CopyChoice(const std::string& v) {
	if (v == "OnlyEngineers" || v == "true") return CopyQueue::Engineers;
	return v == "OnlyEngineersAddToSelection" ? CopyQueue::EngineersAddToSelection : CopyQueue::Off;
}

// PARITY: bigger strategic build icons: 0 off, 1 bigger, 2 bigger with the tech marker
inline int StrategicLevel(const std::string& v) {
	if (v == "true" || v == "1") return 1;
	return v == "2" ? 2 : 0;
}

// PARITY: player names: on, or allies only (an enemy shows as "Player <n>"); "false": the older hidden state
inline std::optional<std::string> PlayerName(const std::string& choice, const std::string& name, bool enemy, int army) {
	if (choice == "false" || choice == "off") return std::nullopt;
	if (choice == "allies-only" && enemy) return "Player " + std::to_string(army);
	return name;
}

// PARITY: the volume sliders, 0 to 100 in steps of 1
constexpr int VOLUME_FULL = 100, VOLUME_STEP = 1;
// PARITY: shadow resolution 512 to 2048 in steps of 256, default 1024
constexpr int SHADOW_RES_FROM = 512, SHADOW_RES_TO = 2048, SHADOW_RES_STEP = 256, SHADOW_RES_DEFAULT = 1024;
inline std::vector<int> ShadowResolutions() {
	std::vector<int> out;
	for (int s = SHADOW_RES_FROM; s <= SHADOW_RES_TO; s += SHADOW_RES_STEP) out.push_back(s);
	return out;
}

} // namespace KT1::Core::Front

#endif
