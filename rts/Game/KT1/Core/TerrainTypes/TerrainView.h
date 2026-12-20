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

// Weather sits above the visible surface, including over deep water.
inline float WeatherBase(float ground, float lift) {
	return std::max(ground, 0.0f) + lift;
}

inline bool FogEnabled(bool atmosphere, bool requested, float end, float slope) {
	return atmosphere && requested && end > 0.0f && slope > 0.0f;
}

} // namespace KT1::Core::TerrainView
