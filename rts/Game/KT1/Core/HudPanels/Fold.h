/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// UI24: a bar's collapse arrow (ui-scan SEL-038, PAN-117, PAN-143). PARITY: lua.nx2:lua/ui/game/controlgroups.lua, avatars.lua,
// multifunction.lua: the arrow hides the bar and brings it back with the open or close cue, and the choice is not saved. The
// original slides the bar at 1000 px/s when UI animations are on; ours shows and hides at once, as the original does with them off.
#ifndef KT1_CORE_HUD_PANELS_FOLD_H
#define KT1_CORE_HUD_PANELS_FOLD_H

namespace KT1::Core::HudPanels {

struct Fold {
	static constexpr float SLIDE = 1000.0f;   // PARITY: px a second, the original's slide (not drawn yet)
	bool folded = false;                      // not saved, as the original
	// the cue to play: "close" as the bar goes, "open" as it comes back
	const char* Toggle() {
		folded = !folded;
		return folded ? "close" : "open";
	}
	// the arrow points the way the bar will go: a bar on the right edge folds to the right
	const char* Arrow(bool rightEdge) const {
		const bool right = rightEdge != folded;
		return right ? "&gt;" : "&lt;";
	}
};

} // namespace KT1::Core::HudPanels

#endif
