/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The minimap window (brief MM-WINDOW, LuaUI/lib/mm_window.lua): the panel's rectangle in screen pixels from the top left, moved,
// resized, expanded and closed, kept inside the screen. No engine include.

#ifndef KT1_CORE_HUD_PANELS_MAP_WINDOW_H
#define KT1_CORE_HUD_PANELS_MAP_WINDOW_H

#include <algorithm>
#include <optional>

namespace KT1::Core::HudPanels {

struct MapWindow {
	static constexpr float LEAST = 150.0f;   // REQ MM-WINDOW: px, the smallest width and height
	struct Place { float x = 0, y = 0, w = 0, h = 0; };
	std::optional<Place> place;              // none: the skin's own place
	bool expanded = false, closed = false;   // expanded: the skin's larger size, over the place, which is kept

	void Keep(float sw, float sh) {
		if (!place) return;
		auto& p = *place;
		p.w = std::max(LEAST, std::min(sw, p.w));
		p.h = std::max(LEAST, std::min(sh, p.h));
		p.x = std::max(0.0f, std::min(sw - p.w, p.x));
		p.y = std::max(0.0f, std::min(sh - p.h, p.y));
	}
	void Move(float dx, float dy, float sw, float sh) {
		if (expanded || !place) return;
		place->x += dx;
		place->y += dy;
		Keep(sw, sh);
	}
	void Resize(float dw, float dh, float sw, float sh) {
		if (expanded || !place) return;
		place->w += dw;
		place->h += dh;
		Keep(sw, sh);
	}
};

} // namespace KT1::Core::HudPanels

#endif
