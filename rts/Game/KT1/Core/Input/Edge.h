/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The engine's screen-edge scroll band (LuaUI/lib/edge_band.lua). No engine include.

#ifndef KT1_CORE_INPUT_EDGE_H
#define KT1_CORE_INPUT_EDGE_H

#include <algorithm>

namespace KT1::Core::Input {

inline constexpr float BAND_PX = 1.0f;    // parity plan 2 C-10: the exact edge pixel (was 2, owner bug 2026-10-29)

struct Band { int x = 1, y = 1; };
// the engine's band in pixels for a window width, a view height and its fraction
inline Band Border(float width, float height, float share) {
	return {std::max(1, static_cast<int>(width * share)), std::max(1, static_cast<int>(height * share))};
}
// the fraction for a band on the longer axis: half a pixel over, so rounding never drops it
inline float BandShare(float width, float height, float px = BAND_PX) {
	constexpr float OVER = 0.5f;          // DESIGN
	return (px + OVER) / std::max({width, height, 1.0f});
}
inline bool InBand(float x, float y, float width, float height, float share) {
	const auto border = Border(width, height, share);
	return std::min(x, width - 1 - x) < static_cast<float>(border.x) || std::min(y, height - 1 - y) < static_cast<float>(border.y);
}

} // namespace KT1::Core::Input

#endif
