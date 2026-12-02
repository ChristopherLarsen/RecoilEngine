/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_REGISTRY_HUD_CONTROLS_DEFAULTS_H
#define KT1_CORE_REGISTRY_HUD_CONTROLS_DEFAULTS_H

#include <string_view>

namespace KT1::Core::Registry {

inline constexpr char HUD_CONTROLS_PREVIEW_GAME[] = "Kardashev Type One 0.2.1-u04-hud";
inline constexpr char HUD_CONTROLS_PREVIEW_MARKER[] = "gamedata/kt1/defaults/hud-controls-v1.txt";
inline constexpr int HUD_CONTROLS_PREVIEW_VERSION = 1; // DESIGN: first selected-primary HUD controls contract

inline constexpr bool HudControlsPreview(std::string_view game) {
	return game == HUD_CONTROLS_PREVIEW_GAME;
}

inline constexpr bool HudControlsPreviewDefault(std::string_view ruleKey) {
	return ruleKey == "hudquick" || ruleKey == "hudrangefilters";
}

} // namespace KT1::Core::Registry
#endif
