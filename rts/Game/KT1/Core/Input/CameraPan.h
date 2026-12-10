/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Camera panning (CAM-004): key and edge speed, the middle-button grab and the focus limits. No engine include.

#ifndef KT1_CORE_INPUT_CAMERA_PAN_H
#define KT1_CORE_INPUT_CAMERA_PAN_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Input {

// REQ CAM-004 v3 R2, R3: keys and edge, distance units per second; proportional to the zoom distance
inline float PanRate(float perDist, float dist, float speed, float fast) { return perDist * dist * speed * fast; }

struct PanStep { float right = 0.0f, forward = 0.0f; };
// REQ CAM-004 v3 R5, R12: the focus move that keeps the ground under the pointer. dx right and dy down in pixels,
// dist / longSide ground per pixel, the vertical one stretched by the view's elevation; sign -1 inverts
inline PanStep GrabDrag(float dx, float dy, float dist, float longSide, float elev, float sign) {
	const float k = sign * dist / std::max(1.0f, longSide);
	return {-dx * k, dy * k / std::max(0.1f, std::sin(elev))};   // DESIGN: the floor guards a view along the ground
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
