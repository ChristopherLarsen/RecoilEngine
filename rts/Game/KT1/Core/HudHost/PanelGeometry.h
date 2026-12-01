/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01 panel rectangles and camera-clearance geometry from the shared HUD.

#ifndef KT1_CORE_HUDHOST_PANEL_GEOMETRY_H
#define KT1_CORE_HUDHOST_PANEL_GEOMETRY_H

#include <array>
#include <optional>
#include <string>

namespace KT1::Core::HudHost {

struct PanelRect {
	float x, y, width, height;
};

inline std::optional<PanelRect> VisiblePanelRect(float left, float top, float width, float height,
		float viewHeight) {
	if (width <= 0.0f || height <= 0.0f) return std::nullopt;
	return PanelRect{left, viewHeight - top - height, width, height};
}

// DESIGN (hud_core.lua MAP_CLEAR_IDS): the fixed frame-panel order is part of the camera signature.
inline constexpr std::array CLEAR_PANEL_IDS{"eco", "minimap", "rcol", "clockbar", "orders"};
using ClearBounds = std::array<float, 4>;
struct PanelClearance {
	std::array<ClearBounds, CLEAR_PANEL_IDS.size()> bounds;
	std::size_t count = 0;
	std::string signature;
};

template<class Read, class Format>
PanelClearance CollectPanelClearance(Read read, Format format, float viewWidth, float viewHeight) {
	PanelClearance out;
	for (const char* id : CLEAR_PANEL_IDS) {
		const auto rect = read(id);
		if (!rect || !(rect->width > 0.0f && rect->height > 0.0f)) continue;
		// DESIGN (hud_core.lua MapClear): map pixel coordinates to -1..1, with y up.
		out.bounds[out.count++] = {
			rect->x / viewWidth * 2.0f - 1.0f, rect->y / viewHeight * 2.0f - 1.0f,
			(rect->x + rect->width) / viewWidth * 2.0f - 1.0f,
			(rect->y + rect->height) / viewHeight * 2.0f - 1.0f,
		};
		if (!out.signature.empty()) out.signature += ' ';
		out.signature += id;
		char pixels[128];  // DESIGN: Lua formatter's buffer, sufficient for the fixed precision.
		char separator = ':';
		for (const float value : {rect->x, rect->y, rect->width, rect->height}) {
			format(value, pixels);
			out.signature += separator;
			out.signature += pixels;
			separator = ',';
		}
	}
	return out;
}

} // namespace KT1::Core::HudHost

#endif
