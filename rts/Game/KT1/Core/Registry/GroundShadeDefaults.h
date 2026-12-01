/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_REGISTRY_GROUND_SHADE_DEFAULTS_H
#define KT1_CORE_REGISTRY_GROUND_SHADE_DEFAULTS_H

#include <string_view>

#include "Switch.h"

namespace KT1::Core::Registry {

inline constexpr char GROUND_SHADE_DEFAULT_GAME[] = "Kardashev Type One 0.2.1-d08-defaults";
inline constexpr char GROUND_SHADE_DEFAULT_ARCHIVE[] = "gamedata/kt1/defaults/groundshade-v1.txt";
inline constexpr char FX_EVENTS_DEFAULT_ARCHIVE[] = "gamedata/kt1/defaults/fxevents-v1.txt";
inline constexpr char GROUND_SHADE_DEFAULT_SAVE_SEAL[] = " kt1-d08-defaults-v1:";
inline constexpr char GROUND_SHADE_FULL_STATE_LAYOUT[] = "full:";

inline constexpr bool GroundShadeDefaultPreview(std::string_view game) {
	return game == GROUND_SHADE_DEFAULT_GAME;
}

inline constexpr bool PreviewEffectsDefault(std::string_view ruleKey) {
	return ruleKey == "groundshade" || ruleKey == "fxevents";
}

inline constexpr SwitchMode GroundShadePreviewMode(SwitchMode shade, SwitchMode events) {
	return shade == SwitchMode::On && events != SwitchMode::On ? SwitchMode::Off : shade;
}

inline constexpr const char* GroundShadePreviewSaveSeal(std::string_view game) {
	return GroundShadeDefaultPreview(game) ? GROUND_SHADE_DEFAULT_SAVE_SEAL : nullptr;
}

inline constexpr bool HasGroundShadePreviewSaveSeal(std::string_view version) {
	return version.find(GROUND_SHADE_DEFAULT_SAVE_SEAL) != std::string_view::npos;
}

} // namespace KT1::Core::Registry

#endif
