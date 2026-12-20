/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 team colour while a unit is built (audit-team-color-emissive-bloom, NEXT build-teamcolor-fade).
// PARITY: the original's mesh shader gives a unit under construction no team colour until it is 90% built, then
// ramps it in over the last 10%: factor = built >= 0.9 ? (built - 0.9) * 10 : 0. A finished unit has full team colour.
// ModelFragProgGL4.glsl kt1TeamFade computes the same from kt1Build.x (the part still to build).

#ifndef KT1_TEAM_COLOR_FADE_H
#define KT1_TEAM_COLOR_FADE_H

#include <algorithm>

namespace KT1::TeamColorFade {

constexpr float START = 0.9f;   // PARITY: built share where team colour starts
constexpr float RAMP = 10.0f;   // PARITY: 1 / the last 10%

// remaining: the share still to build (0 when finished)
inline float Factor(float remaining) {
	if (remaining <= 0.0f) return 1.0f;
	const float built = 1.0f - std::min(remaining, 1.0f);
	return std::clamp((built - START) * RAMP, 0.0f, 1.0f);
}

} // namespace KT1::TeamColorFade

#endif
