/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Camera panning (CAM-004): key and edge speed, the middle-button grab and the focus limits. No engine include.

#ifndef KT1_CORE_INPUT_CAMERA_PAN_H
#define KT1_CORE_INPUT_CAMERA_PAN_H

#include <algorithm>
#include <cmath>
#include <optional>

namespace KT1::Core::Input {

// REQ CAM-004 v3 R2, R3: keys and edge, distance units per second; proportional to the zoom distance
inline float PanRate(float perDist, float dist, float speed, float fast) { return perDist * dist * speed * fast; }

struct PanStep {
	float right = 0.0f, forward = 0.0f;
	bool operator==(const PanStep&) const = default;
};

// 19-007: a pan channel (screen edge, arrow keys) is on unless explicitly off; an absent setting counts as on
inline bool PanChannelOn(std::optional<bool> setting) { return !setting.has_value() || *setting; }
// 19-007: an off channel's step is zero; controllers skip Pan()/Update() on a zero step
inline PanStep GatePan(PanStep step, bool on) { return on ? step : PanStep{}; }
// RR-20, PARITY:faf-re ui/UiRuntimeTypes.cpp:21813, 21862 (read by Windows): no keyboard or edge pan runs while Alt is down
inline bool PanRuns(bool on, bool alt) { return on && !alt; }
// REQ CAM-004 v3 R5, R12, parity plan 2 C-10: the middle-drag focus move. dx right and dy down in pixels; both axes move
// the visible width at the focus over the view's width per pixel (forward flattened onto the ground, not stretched by
// the elevation, as the original); sign -1 inverts
inline PanStep GrabDrag(float dx, float dy, float width, float viewWidth, float sign) {
	const float k = sign * width / std::max(1.0f, viewWidth);
	return {-dx * k, dy * k};
}
// C-10: keys and edge, elmos per second: `px` view pixels a second, a pixel being the visible width over the view's width
inline float PanRatePx(float px, float width, float viewWidth, float speed, float fast) {
	return px * width / std::max(1.0f, viewWidth) * speed * fast;
}
// REQ CAM-004 v3 R7, R9: one axis of the focus limit, inset from both borders; the middle where the insets meet
// or the zoom is at its farthest (pinned)
inline float InsetClamp(float p, float lo, float hi, float inset, bool pinned) {
	if (pinned || hi - lo <= 2.0f * inset) return (lo + hi) * 0.5f;
	return std::clamp(p, lo + inset, hi - inset);
}

// the same with a different inset at each end; a negative inset lets the focus out past that border
inline float InsetClamp(float p, float lo, float hi, float insetLo, float insetHi, bool pinned) {
	if (pinned || hi - lo <= insetLo + insetHi) return (lo + hi) * 0.5f;
	return std::clamp(p, lo + insetLo, hi - insetHi);
}

} // namespace KT1::Core::Input

#endif
