/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The Bulkhead look's menu: its button unfolds a row of four beside the clock, and one of the four opens the game menu's list.
#ifndef KT1_CORE_HUD_SESSION_MENU_H
#define KT1_CORE_HUD_SESSION_MENU_H

#include <algorithm>

namespace KT1::Core::HudSession {

struct Menu {
	bool row = false, list = false;

	void Row(bool open) {
		row = open;
		brought = false;
		list = list && open;
	}
	void List(bool open) {                // the key opens the row with it, and a row it opened goes with it
		if (open && !row) row = brought = true;
		if (!open && brought) row = brought = false;
		list = open;
	}
	// A modal can open and close between the Rml click and delivery of
	// that click. Dismiss the list now and ignore this batch of clicks.
	void ModalOpened() {
		Row(false);
		discardClicks = true;
	}
	bool AcceptClick(bool blocked) const { return !discardClicks && !blocked; }
	void ClicksDrained() { discardClicks = false; }
private:
	bool brought = false;
	bool discardClicks = false;
};

constexpr float ROW = 144.0f;             // DESIGN: dp, four buttons of 36
// The bar at x, w wide on a screen of W: the row goes to the left when the right has no room for it and the left has
inline bool UnfoldsLeft(float x, float w, float W) { return x + w + ROW > W && x >= ROW; }
// The left edge of a box w wide centred on `middle`, kept on a screen of W
inline float Centred(float middle, float w, float W) { return std::max(0.0f, std::min(middle - w / 2, W - w)); }   // DESIGN: half

} // namespace KT1::Core::HudSession

#endif
