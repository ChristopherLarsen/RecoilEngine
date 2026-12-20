/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 unit emissive (audit-team-color-emissive-bloom, NEXT unit-emissive-add).
// PARITY: the original adds emissive light rather than replacing the lit colour: albedo * (light + emissive * 2.0),
// where the emissive channel times glowMultiplier 2.0. So a glowing texel keeps its lit shading under the glow, and
// the result can pass 1 (clipped by the 8-bit target). ModelFragProgGL4.glsl kt1ArtColor (and the game's
// art_unit.frag) compute color += albedo * kt1ArtEmissive * emissive.

#ifndef KT1_UNIT_EMISSIVE_H
#define KT1_UNIT_EMISSIVE_H

#include <algorithm>

namespace KT1::UnitEmissive {

constexpr float GAIN = 2.0f;   // PARITY: glowMultiplier

// one channel: the lit colour plus the emissive light
inline float Add(float lit, float albedo, float emissive) {
	return lit + albedo * GAIN * std::clamp(emissive, 0.0f, 1.0f);
}

} // namespace KT1::UnitEmissive

#endif
