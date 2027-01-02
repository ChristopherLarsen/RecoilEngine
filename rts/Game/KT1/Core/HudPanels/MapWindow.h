/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The minimap window (brief MM-WINDOW, LuaUI/lib/mm_window.lua): the panel's rectangle in screen pixels from the top left, moved,
// resized, expanded and closed, kept inside the screen. No engine include.

#ifndef KT1_CORE_HUD_PANELS_MAP_WINDOW_H
#define KT1_CORE_HUD_PANELS_MAP_WINDOW_H

#include <algorithm>
#include <optional>

namespace KT1::Core::HudPanels {

// Profiles store screen pixels. An absolutely positioned child of the HUD column
// needs offsets relative to the column, but its bounds are still the whole screen.
struct WindowOffset { float x, y; };
inline WindowOffset WindowPosition(float x, float y, float w, float h, float sw, float sh, float parentX = 0, float parentY = 0) {
	return {std::clamp(x, 0.0f, std::max(0.0f, sw - w)) - parentX,
	        std::clamp(y, 0.0f, std::max(0.0f, sh - h)) - parentY};
}

struct MapWindow {
	static constexpr float LEAST = 150.0f;   // REQ MM-WINDOW: px, the smallest width and height
	struct Place { float x = 0, y = 0, w = 0, h = 0; };
	std::optional<Place> place;              // none: the skin's own place
	bool expanded = false, closed = false;   // expanded: the skin's larger size, over the place, which is kept

	// Owner 2026-12-31 "Show by default" (docs/decisions/2026-12-31-minimap-shown-by-default.md): open from the start in both looks.
	// Older releases wrote the closed state into every Glass profile without the player's choice, so a profile without the
	// mark `shown` opens once; true: write the mark and the open state. After that the player's choice stays.
	// Bulkhead always started open: its `away` was the player's own choice.
	bool LoadClosed(bool bulkhead, std::optional<bool> glass, bool away, bool shown) {
		closed = bulkhead ? away : shown && glass.value_or(false);
		return !shown;
	}

	// The control strip sits above the rectangle. Leave it reachable even after changing displays.
	void Keep(float sw, float sh, float strip = 0.0f) {
		if (!place || !(sw > 0.0f && sh > 0.0f)) return;
		auto& p = *place;
		const float top = std::clamp(strip, 0.0f, std::max(0.0f, sh - 1.0f));
		p.w = std::min(sw, std::max(LEAST, p.w));
		p.h = std::min(sh - top, std::max(LEAST, p.h));
		p.x = std::max(0.0f, std::min(sw - p.w, p.x));
		p.y = std::max(top, std::min(sh - p.h, p.y));
	}
	// where it stands in this view; its own place waits for a view that has room for it again
	std::optional<Place> Shown(float sw, float sh, float strip = 0.0f) const {
		MapWindow copy = *this;
		copy.Keep(sw, sh, strip);
		return copy.place;
	}
	bool SetClosed(bool now, bool hidden) {
		if (hidden || closed == now) return false;
		closed = now;
		return true;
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
