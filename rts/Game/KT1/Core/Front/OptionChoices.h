/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 options: the states of the multi-state option rows (audit-options-menu), read from a profile value's text.
// "true" and "false" are the older on/off rows' values. No engine include.

#ifndef KT1_CORE_FRONT_OPTION_CHOICES_H
#define KT1_CORE_FRONT_OPTION_CHOICES_H

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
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

// PARITY: anti-aliasing off, 2, 4, 8, and 16 where the graphics device has it. Lower steps stay on every device: the window falls back by itself.
constexpr int AA_TOP = 16;
inline std::vector<int> AntiAliasSamples(int deviceMax) {
	std::vector<int> out = {0, 2, 4, 8};
	if (deviceMax >= AA_TOP) out.push_back(AA_TOP);
	return out;
}

// PARITY: the in-game options dialog has the Video tab. The display rows (mode, monitor, resolution, refresh) stay on the game
// menu's Options page, which keeps or reverts a display change; every other video row is in the HUD dialog too.
inline bool HudVideoRow(std::string_view id) {
	return id != "v_display" && id != "v_monitor" && id != "v_res" && id != "v_refresh";
}
// the Video tab after Camera, else after Accessibility, else last; once
inline std::vector<std::string> TabsWithVideo(std::vector<std::string> tabs) {
	if (std::find(tabs.begin(), tabs.end(), "Video") != tabs.end()) return tabs;
	auto at = std::find(tabs.begin(), tabs.end(), "Camera");
	if (at == tabs.end()) at = std::find(tabs.begin(), tabs.end(), "Accessibility");
	tabs.insert(at == tabs.end() ? tabs.end() : at + 1, "Video");
	return tabs;
}

} // namespace KT1::Core::Front

#endif
