/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 WorldLooks: what the four systems of this folder ask of the settings, the match and the map.

#ifndef KT1_LOOK_CONFIG_H
#define KT1_LOOK_CONFIG_H

#include <algorithm>
#include <cmath>
#include <string>
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Looks {

// The switch controls enablement separately. At 100% keep the original additive mix.
inline float BloomMix(float percent) {
	constexpr float ADD = 0.55f;   // DESIGN: fraction of blurred light added back
	return ADD * (std::isfinite(percent) ? std::clamp(percent, 25.0f, 150.0f) : 100.0f) / 100.0f;
}

inline float AnimationSeconds(int step, float fraction) {
	return (static_cast<float>(step) + fraction) * Core::Rate::StepSeconds();
}

bool FrontEnd();                                           // mod option frontend=1: no world is drawn
bool SettingOn(const std::string& key, bool fallback);     // "1"/"true", "0"/"false"; else the fallback (fx_settings.lua)
float SettingNumber(const std::string& key, float fallback);
bool GuardLimits();                                        // the frame rate guard skips optional effects now
void Command(const std::string& command);                  // Spring.SendCommands
struct MapLook {
	std::string biome = "meadow";
	std::string ownBiome;                                  // what the map names; "": none
	std::string weather;                                   // the map's own choice of weather; "": by biome
};
MapLook ReadMapLook();                                     // mapconfig/map_meta

} // namespace KT1::Looks

#endif
