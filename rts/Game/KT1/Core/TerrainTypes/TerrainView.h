/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>

namespace KT1::Core::TerrainView {

struct Range { int first, last; };

// Clip before converting to grid indices. Include a partial final map cell.
inline Range Cells(float eye, float radius, float extent, float cell) {
	const float lo = std::clamp(eye - radius, 0.0f, extent);
	const float hi = std::clamp(eye + radius, 0.0f, extent);
	if (lo >= hi) return {0, -1};
	return {static_cast<int>(lo / cell), static_cast<int>(std::ceil(hi / cell)) - 1};
}

inline bool InRadius(float dx, float dy, float dz, float radius) {
	return dx * dx + dy * dy + dz * dz <= radius * radius;
}

struct Site {
	float x, z, hx, hz;
	bool Covers(float px, float pz, float margin) const {
		return std::abs(px - x) <= hx + margin && std::abs(pz - z) <= hz + margin;
	}
};

inline bool Inset(float x0, float z0, float x1, float z1, float width, float depth) {
	return x1 > x0 && z1 > z0 && (x0 > 0 || z0 > 0 || x1 < width || z1 < depth);
}

// The dark ring (original parity): the strip between a playable rectangle and the terrain edge, as four
// non-overlapping bands (left and right full depth, top and bottom between them). Empty bands are skipped.
struct Band { float x0, z0, x1, z1; };
inline int RingBands(float x0, float z0, float x1, float z1, float width, float depth, Band (&out)[4]) {
	if (!Inset(x0, z0, x1, z1, width, depth)) return 0;
	int n = 0;
	const auto add = [&](float ax, float az, float bx, float bz) {
		if (bx > ax && bz > az) out[n++] = {ax, az, bx, bz};
	};
	add(0, 0, x0, depth);
	add(x1, 0, width, depth);
	add(x0, 0, x1, z0);
	add(x0, z1, x1, depth);
	return n;
}

// Whether the ground hides the end of a ray: any of the steps - 1 points between its ends lies more than `clear` under the
// ground. No ground is above `top`, so a point that clears it is not looked up.
template<typename Ground>
bool GroundHides(const float (&from)[3], const float (&to)[3], int steps, float clear, float top, Ground&& ground) {
	for (int i = 1; i < steps; ++i) {
		const float share = static_cast<float>(i) / steps;
		const float y = from[1] + (to[1] - from[1]) * share;
		if (y + clear >= top) continue;
		if (ground(from[0] + (to[0] - from[0]) * share, from[2] + (to[2] - from[2]) * share) > y + clear) return true;
	}
	return false;
}

// Weather sits above the visible surface, including over deep water.
inline float WeatherBase(float ground, float lift) {
	return std::max(ground, 0.0f) + lift;
}

inline bool FogEnabled(bool atmosphere, bool requested, float end, float slope) {
	return atmosphere && requested && end > 0.0f && slope > 0.0f;
}

} // namespace KT1::Core::TerrainView
