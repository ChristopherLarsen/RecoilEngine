/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Vision: the player's reduced motion choice (no ripples in the jammer rings), set by the WorldView panel.

#ifndef KT1_DRAW_VISION_MOTION_H
#define KT1_DRAW_VISION_MOTION_H

namespace KT1::VisionOverlay {

inline bool& ReducedMotion() {
	static bool on = false;
	return on;
}
inline void SetReducedMotion(bool on) { ReducedMotion() = on; }

} // namespace KT1::VisionOverlay

#endif
