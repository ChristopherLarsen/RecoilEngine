/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// ORD-RECLAIM-CLICK: pick a thin prop (a tree) under an armed Reclaim click by its footprint. No engine include.

#pragma once

#include <algorithm>

namespace KT1::Core::Input {

constexpr float PROP_PICK_MIN = 12.0f; // PLACEHOLDER: elmos, smallest prop pick radius

// a candidate prop as the pick reads it: 2D offset from the click, radius, and whether it may be picked
struct PropSeen { float dx = 0.0f, dz = 0.0f, radius = 0.0f; bool pickable = true; };

// index of the nearest pickable prop whose footprint covers the click, -1 when none
template<typename It> int PickProp(It first, It last) {
	int best = -1, i = 0; float bestD2 = 1e30f;
	for (It it = first; it != last; ++it, ++i) {
		const PropSeen& p = *it;
		if (!p.pickable) continue;
		const float r = std::max(PROP_PICK_MIN, p.radius), d2 = p.dx * p.dx + p.dz * p.dz;
		if (d2 <= r * r && d2 < bestD2) { bestD2 = d2; best = i; }
	}
	return best;
}

} // namespace KT1::Core::Input
