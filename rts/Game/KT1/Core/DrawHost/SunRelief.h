/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 drawing host: SunRelief, how a ground layer's relief catches the sun, worked out once for each texel and kept in the unused
// alpha of the layer's colour, so that the ground's shader reads one texture where it read two. The shader only ever used the
// dot product of the layer's normal and the sun, and a filtered dot product is the dot product of the filtered normal.
// Engine-free: tested in Test/DrawHost/SunReliefTest.cpp.

#ifndef KT1_CORE_DRAW_HOST_SUN_RELIEF_H
#define KT1_CORE_DRAW_HOST_SUN_RELIEF_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace KT1::Core::DrawHost::SunRelief {

struct Range { float low = 0.0f, span = 1.0f; };   // the dot product is low + alpha * span, alpha 0 to 1

// tangent normal (x, y, z up in blue) against the sun, as terrain_stack.frag: blue up, green to z
inline float Dot(const uint8_t* normal, const float (&sun)[3]) {
	const auto n = [normal](int i) { return normal[i] / 255.0f * 2.0f - 1.0f; };
	return n(0) * sun[0] + n(1) * sun[2] + n(2) * sun[1];
}

// `colour` and `normal`: `texels` times RGBA. Only the colour's alpha is written, over the layer's own range: finer steps.
inline Range Bake(uint8_t* colour, const uint8_t* normal, size_t texels, const float (&sun)[3]) {
	if (texels == 0) return {};
	float low = Dot(normal, sun), high = low;
	for (size_t i = 1; i < texels; ++i) {
		const float d = Dot(normal + 4 * i, sun);
		low = std::min(low, d);
		high = std::max(high, d);
	}
	const Range r{low, std::max(high - low, 1e-6f)};
	for (size_t i = 0; i < texels; ++i)
		colour[4 * i + 3] = static_cast<uint8_t>(std::lround(std::clamp((Dot(normal + 4 * i, sun) - r.low) / r.span, 0.0f, 1.0f) * 255.0f));
	return r;
}

} // namespace KT1::Core::DrawHost::SunRelief

#endif
