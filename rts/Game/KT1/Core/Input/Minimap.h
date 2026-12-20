/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// UI-GAP-005 R1 and R6: a camera drag stays captured outside the map. Only nearby clicks form a double click.
#ifndef KT1_CORE_INPUT_MINIMAP_H
#define KT1_CORE_INPUT_MINIMAP_H

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <utility>

namespace KT1::Core::Input {

// Screen fractions are bottom-up. Undo the quarter turns used by IconLexicon::MinimapView before
// returning fractions of the world width and depth, including the clamped edge of an outside drag.
inline std::pair<float, float> MapFractions(float x, float y, int turns) {
	x = std::clamp(x, 0.0f, 1.0f);
	y = std::clamp(y, 0.0f, 1.0f);
	switch (turns) {
		case 1: return {y, x};
		case 2: return {1.0f - x, y};
		case 3: return {1.0f - y, 1.0f - x};
		default: return {x, 1.0f - y};
	}
}

// audit-minimap: the original's colours. The camera outline is yellow for the view that has focus (one view here).
// Pings: alert and marker yellow, move blue, attack red.
struct MapColour { float r, g, b; };
inline constexpr MapColour CameraOutlineColour(bool focused = true) {
	return focused ? MapColour{1.0f, 1.0f, 0.0f} : MapColour{1.0f, 0.0f, 0.0f};
}
inline MapColour PingColour(std::string_view kind) {
	if (kind == "move") return {0.2f, 0.4f, 1.0f};
	if (kind == "attack") return {1.0f, 0.15f, 0.1f};
	return {1.0f, 0.9f, 0.1f};   // alert, marker
}

class MapGesture {
public:
	bool Press(float x, float y, float now, float tolerance) {
		constexpr float MAX_CLICK_INTERVAL_S = 0.35f;   // DESIGN: UI-SPEC 11.2, seconds
		const bool quick = previous && now - previous->time <= MAX_CLICK_INTERVAL_S && previous->Near(x, y);
		previous.reset();
		active = Click{x, y, now, tolerance};
		canRepeat = !quick;
		return quick;
	}
	bool Move(float x, float y) {
		if (!active) return false;
		if (!active->Near(x, y)) canRepeat = false;
		return true;
	}
	bool Release(float x, float y) {
		if (!Move(x, y)) return false;
		if (canRepeat) previous = active;
		active.reset();
		return true;
	}
	void Cancel() {
		active.reset();
		previous.reset();
	}

private:
	struct Click {
		float x, y, time, tolerance;
		bool Near(float px, float py) const { return std::max(std::abs(px - x), std::abs(py - y)) <= tolerance; }
	};
	std::optional<Click> active, previous;
	bool canRepeat = false;
};

} // namespace KT1::Core::Input

#endif
