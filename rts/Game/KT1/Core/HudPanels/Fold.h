/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// UI24: a bar's collapse arrow (ui-scan SEL-038, PAN-117, PAN-143). PARITY: lua.nx2:lua/ui/game/controlgroups.lua:171-214,
// multifunction.lua:1055-1096, avatars.lua:79-104: the arrow hides the bar and brings it back with the open or close cue, and
// the choice is not saved. With the interface animations on, the bar slides out and back at 1000 px/s and is hidden once it is
// all the way out; with them off it shows and hides at once. The arrow itself shows and hides at once and stays where it is.
#ifndef KT1_CORE_HUD_PANELS_FOLD_H
#define KT1_CORE_HUD_PANELS_FOLD_H

#include <algorithm>

namespace KT1::Core::HudPanels {

struct Fold {
	static constexpr float SLIDE = 1000.0f;   // PARITY: px a second, the original's slide
	bool folded = false;                      // where the bar is going; not saved, as the original
	float out = 0.0f;                         // the share of the span slid away: 0 in place, 1 gone
	float span = 0.0f;                        // px the bar travels: its width, taken while it stands open
	// the cue to play: "close" as the bar goes, "open" as it comes back. A second click mid-slide turns it where it is.
	const char* Toggle() {
		folded = !folded;
		return folded ? "close" : "open";
	}
	// the arrow points the way the bar will go: a bar on the right edge folds to the right. It turns at the click, as the original.
	const char* Arrow(bool rightEdge) const {
		const bool right = rightEdge != folded;
		return right ? "&gt;" : "&lt;";
	}
	// the bar's width, read while it stands open; a moving or folded bar keeps the last one
	void Measure(float width) {
		if (!folded && out == 0.0f && width > 0.0f) span = width;
	}
	// a frame of `dt` seconds; with the animations off, or no width yet, the bar jumps. True when it moved.
	bool Step(float dt, bool animate) {
		const float target = folded ? 1.0f : 0.0f, was = out;
		if (!animate || span <= 0.0f) out = target;
		else if (dt > 0.0f) {
			const float step = SLIDE * dt / span;
			out = target > out ? std::min(target, out + step) : std::max(target, out - step);
		}
		return out != was;
	}
	bool Moving() const { return out != (folded ? 1.0f : 0.0f); }
	bool Gone() const { return folded && out >= 1.0f; }   // all the way out: the arrow alone
	// px the bar's items stand from their place: toward the edge the bar folds to
	float Px(bool rightEdge) const { return (rightEdge ? out : -out) * span; }
};

} // namespace KT1::Core::HudPanels

#endif
