/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 units under water (NEXT water-unit-tint, audit WVX-13): each drawn point of a unit or wreck darkens with its depth and takes
// on the water's colour. PARITY (effects.nx2 effects/mesh.fx:601-634 ApplyWaterColor, the advanced water): with s = depth over the
// map's surface-to-abyss height, 0 to 1, the light is weakened by exp(-2 s) on its way down and by exp(-s / cosV) on its way to the
// camera; emitted light only by the second; then the water's own colour is mixed in by the share that was lost. No fog of its own.
// ModelFragProgGL4.glsl kt1Underwater computes the same.

#ifndef KT1_UNDERWATER_TINT_H
#define KT1_UNDERWATER_TINT_H

#include <algorithm>
#include <cmath>

namespace KT1::UnderwaterTint {

// PARITY: Seton's Clutch, surface 17.5 and abyss 2.5 map units (docs/art/MAP-TEXTURE-INTEGRATION.md), 8 elmos each. DESIGN: one value
// for every map, since our maps have no abyss height
constexpr float ABYSS_ELMOS = 120.0f;
// DESIGN: our water colours are the light on the sea floor (SMFFragProg.glsl), which its texture darkens; a unit fades to that sum.
// Fitted to the open water beside the ships in L21916 (t2_fxlab: drawn 0.055 0.12 0.135, minColor 0.08 0.20 0.22)
constexpr float FLOOR_SHADE = 0.6f;

struct Light { float in = 1.0f, out = 1.0f; };   // what is left of the light on its way down, and of it all on its way up

// depth: elmos under the surface; cosV: up component of the unit vector from the point to the camera
inline Light Left(float depth, float cosV) {
	const float s = std::clamp(depth / ABYSS_ELMOS, 0.0f, 1.0f);
	return {std::exp(-2.0f * s), std::exp(-s / std::max(cosV, 0.0001f))};
}

// one channel; base, deep: the map water's baseColor and minColor, in place of the original's colour ramp (read at the lost share)
inline float Shade(float lit, float emitted, float depth, float cosV, float base, float deep) {
	const Light l = Left(depth, cosV);
	const float lost = 1.0f - l.in * l.out;
	const float water = (base + (deep - base) * lost) * FLOOR_SHADE;
	const float seen = (lit * l.in + emitted) * l.out;
	return seen + (water - seen) * lost;
}

} // namespace KT1::UnderwaterTint

#endif
