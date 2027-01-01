/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the size of the marks on a unit (its bars, the selection corners), from its model at rest. No engine include.
// DESIGN (owner 2027-01-01: "We calculate the health bar position once, and the health bar should stay in that position for the
// lifetime of the unit"; "the reticle is way too big for the size of the unit"). One box a model, so nothing here follows a leg, a
// turret or a tilt. Until then both marks went by a sphere: it moved with every step, and it counts a tower's height as width.

#ifndef KT1_CORE_HUD_MARKS_MARK_SIZE_H
#define KT1_CORE_HUD_MARKS_MARK_SIZE_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::HudMarks {

// how far the model at rest reaches from the unit's position, elmos
struct Drawn {
	float ahead = 0.0f, aside = 0.0f;      // along the model's z and x, the further side of each
	float top = 0.0f;
	float Long() const { return std::max(ahead, aside); }
	float Narrow() const { return std::min(ahead, aside); }
	// the one size both marks go by. A long hull counts less than its length, or the marks would stand far off its sides
	float Reach() const { return 0.75f * Long() + 0.25f * Narrow(); }   // DESIGN: shares
};
inline Drawn DrawnOf(const float (&mins)[3], const float (&maxs)[3]) {
	if (mins[0] > maxs[0]) return {};      // a model of no points
	return {std::max(-mins[2], maxs[2]), std::max(-mins[0], maxs[0]), std::max(0.0f, maxs[1])};
}

// half the selection square's side. footprint: half a structure's longer side, elmos; 0: a unit that moves
inline float ReticleHalf(const Drawn& d, float footprint) {
	constexpr float LEAST = 2.0f, PAD = 1.15f;                                  // DESIGN: elmos, margin
	return std::max({LEAST, d.Reach() * PAD, footprint * PAD});
}

// How far under the unit's position, along the view's up axis, the health bar's middle stands. upY: the height part of the
// direction that is up on screen at the unit: 0 seen from straight above, below 0 where the model's top leans down the screen.
inline float BarDrop(const Drawn& d, float upY, float halfHeight) {
	constexpr float CLEAR = 0.5f;                                               // DESIGN: elmos
	const float flat = std::sqrt(std::max(0.0f, 1.0f - upY * upY));
	return d.Reach() * flat + std::max(0.0f, -upY * d.top) + halfHeight + CLEAR;
}
// the bar's size, elmos: the def's, and at least as wide as the unit's narrower side
inline float BarWidth(const Drawn& d, float def) { return std::max(def, 2.0f * d.Narrow()); }
inline float BarHeight(float width, float def) {
	constexpr float SHAPE = 0.1f, MOST = 1.0f;                                  // DESIGN: of the width; PARITY:BAR-SIZE the default row
	return std::max(def, std::min(width * SHAPE, MOST));
}

} // namespace KT1::Core::HudMarks

#endif
