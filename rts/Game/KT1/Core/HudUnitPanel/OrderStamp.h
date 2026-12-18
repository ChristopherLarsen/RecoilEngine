/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 item 7 (L20230): HUD panels redraw as soon as any unit is given an order, not on their next timer tick, so a
// drag released while paused shows its queued sites and the busy card at once.

#pragma once

#include <cstdint>

namespace KT1::Core::HudUnitPanel {

// Bumped by CCommandAI::GiveCommand for a locally selected unit (a busy match does not refresh every frame). It is a draw-side signal only: no sim code reads it.
inline uint32_t& OrderStamp() { static uint32_t stamp = 0; return stamp; }
inline void OrderGiven() { ++OrderStamp(); }

// A panel refreshes when its timer is due or when an order arrived since its last refresh.
inline bool RefreshDue(float since, float refresh, uint32_t seen, uint32_t now) {
	return since >= refresh || seen != now;
}

} // namespace KT1::Core::HudUnitPanel
