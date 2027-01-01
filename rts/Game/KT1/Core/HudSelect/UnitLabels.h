/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Unit labels around a screen anchor, in interface pixels before UI scaling.
#pragma once

#include <algorithm>
#include <vector>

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

// The player's name over a commander grows with the screen (grow: interface size on this screen) and keeps its lower edge, in pixels.
inline float NameSize(float scale, float grow) { return PLAYER * std::max(scale, grow); }
inline float NameCentre(float scale, float nameSize) { return (OVER - PLAYER * 0.5f) * scale + nameSize * 0.5f; }

struct Area { float x0, y0, x1, y1; };   // screen pixels, y up
// The lowest centre from y up where a text of this size covers none of the areas.
inline float ClearOf(const std::vector<Area>& areas, float x, float y, float width, float height) {
	constexpr float GAP = 2.0f;   // DESIGN: pixels
	const float w = width * 0.5f, h = height * 0.5f;
	for (size_t pass = 0; pass < areas.size(); ++pass) {
		const float from = y;
		for (const auto& a: areas) {
			if (x + w > a.x0 && x - w < a.x1 && y + h > a.y0 && y - h < a.y1) y = a.y1 + h + GAP;
		}
		if (y == from) break;
	}
	return y;
}

inline bool Visible(bool noDraw, bool inVoid, bool attached, bool showAttached) {
	return !noDraw && !inVoid && (!attached || showAttached);
}

} // namespace KT1::Core::HudSelect::Labels
