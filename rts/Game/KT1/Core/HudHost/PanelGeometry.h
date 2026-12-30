/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01 panel rectangles and camera-clearance geometry from the shared HUD.

#ifndef KT1_CORE_HUDHOST_PANEL_GEOMETRY_H
#define KT1_CORE_HUDHOST_PANEL_GEOMETRY_H

#include <array>
#include <optional>
#include <span>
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
// DESIGN: the same of the Bulkhead look, whose panels have no columns
inline constexpr std::array BULKHEAD_CLEAR_IDS{"eco", "bars", "minimap", "score", "clockbar", "ucard", "orders", "build"};
using ClearBounds = std::array<float, 4>;
struct PanelClearance {
	std::array<ClearBounds, BULKHEAD_CLEAR_IDS.size()> bounds;   // the longer of the two lists
	std::size_t count = 0;
	std::string signature;
};

template<class Read, class Format>
PanelClearance CollectPanelClearance(Read read, Format format, float viewWidth, float viewHeight, bool bulkhead = false) {
	static_assert(BULKHEAD_CLEAR_IDS.size() >= CLEAR_PANEL_IDS.size());
	PanelClearance out;
	const std::span<const char* const> ids = bulkhead ? std::span<const char* const>(BULKHEAD_CLEAR_IDS) : std::span<const char* const>(CLEAR_PANEL_IDS);
	for (const char* id : ids) {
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
