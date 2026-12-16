/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit labels around a screen anchor, in interface pixels before UI scaling.
#pragma once

#include <algorithm>

namespace KT1::Core::HudSelect::Labels {

constexpr float OVER = 36.0f, UNDER = 20.0f, PLAYER = 14.0f, GROUP = 11.0f;   // DESIGN: existing HUD label rows
constexpr float NAME = 12.0f, GROUP_UNDER = 32.0f;   // DESIGN: default name size and control-group row

// HudDraw centres text vertically. Separate the centres by at least the two half heights.
inline float Below(float nameSize) {
	return std::max(GROUP_UNDER, UNDER + (nameSize + GROUP) * 0.5f + 0.5f);   // DESIGN: half a pixel clear
}
inline float Above(float size, bool commanderName) {
	return commanderName ? OVER + std::max(PLAYER, (size + PLAYER) * 0.5f + 0.5f) : OVER;
}

inline bool Visible(bool noDraw, bool inVoid, bool attached, bool showAttached) {
	return !noDraw && !inVoid && (!attached || showAttached);
}

} // namespace KT1::Core::HudSelect::Labels
