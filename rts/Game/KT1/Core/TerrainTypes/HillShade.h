/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The hills' own shade (playtest item 34, 2027-01-01): for every height-map corner the height up to which the air is in the
// shade of the ground around it, seen from the sun. Worked out once for the map; a changed piece of ground refreshes only the
// strip it can shade. No live shadow pass is needed for the ground, so the shade is the same at every zoom step.
//
// Rays run along the sun's ground direction, one step of the major axis at a time, each keeping the highest line of sight so
// far. Heights are read between two corners and the result is put back between two rays: one blur of half a cell, no more.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace KT1::Core::HillShade {

inline constexpr int MAX_SIDE = 2049;       // DESIGN: corners a side; a larger map takes every 2nd or 4th corner
inline constexpr float SQUARE = 8.0f;       // the engine's SQUARE_SIZE, elmos
inline constexpr float REACH = 32.0f;       // DESIGN: elmos above and below the ground that the ground channel can tell apart
inline constexpr float SOFT = 6.0f;         // DESIGN: elmos of height over which the edge goes dark: about one square wide (the shaders hold the same)
inline constexpr float MARGIN = 256.0f;     // DESIGN: room in the encoding for ground raised or dug during the match

struct Rect { int x0 = 0, z0 = 0, x1 = -1, z1 = -1;     // inclusive
	bool Empty() const { return x1 < x0 || z1 < z0; }
	void Add(int x, int z) {
		if (Empty()) { x0 = x1 = x; z0 = z1 = z; return; }
		x0 = std::min(x0, x); x1 = std::max(x1, x); z0 = std::min(z0, z); z1 = std::max(z1, z);
	}
};

// 1 in the light, 0 in the shade; over: elmos the shade reaches above the point
inline float Lit(float over) {
	const float t = std::clamp(over / SOFT, 0.0f, 1.0f);
	return 1.0f - t * t * (3.0f - 2.0f * t);
}

class Field {
public:
	// heights: W x H corners, row by row; sun: towards the sun. False: the sun stands straight up or below the ground, no shade.
	bool Full(const float* heights, int W, int H, float sunX, float sunY, float sunZ) {
		width = height = 0;
		const float flat = std::hypot(sunX, sunZ);
		if (heights == nullptr || W < 2 || H < 2 || flat < 1e-4f * std::abs(sunY) || sunY <= 1e-4f) return false;   // DESIGN: no direction to shade in
		step = 1;
		while ((std::max(W, H) - 1) / step + 1 > MAX_SIDE) step *= 2;
		srcW = W;
		width = (W - 1) / step + 1;
		height = (H - 1) / step + 1;
		alongX = std::abs(sunX) >= std::abs(sunZ);
		const float major = alongX ? sunX : sunZ, minor = alongX ? sunZ : sunX;
		forward = major < 0.0f;                                    // away from the sun: towards larger indices
		slant = -minor / std::abs(major);                          // cells aside for each cell away from the sun
		drop = Cell() * std::sqrt(1.0f + slant * slant) * sunY / flat;
		lowest = highest = heights[0];
		for (size_t i = 0, n = static_cast<size_t>(W) * H; i < n; ++i) { lowest = std::min(lowest, heights[i]); highest = std::max(highest, heights[i]); }
		low = lowest - MARGIN;
		range = highest - lowest + 2.0f * MARGIN;
		texels.assign(static_cast<size_t>(width) * height * 2, 0);  // DESIGN: two channels
		Sweep(heights, {0, 0, width - 1, height - 1});
		return true;
	}

	// The ground changed inside r (corners of the height map, inclusive). Returns the texels whose shade changed.
	Rect Refresh(const float* heights, Rect r) {
		if (width == 0) return {};
		r.x0 = std::clamp(r.x0 / step, 0, width - 1); r.x1 = std::clamp(r.x1 / step + 1, 0, width - 1);
		r.z0 = std::clamp(r.z0 / step, 0, height - 1); r.z1 = std::clamp(r.z1 / step + 1, 0, height - 1);
		for (int z = r.z0; z <= r.z1; ++z)
			for (int x = r.x0; x <= r.x1; ++x) { const float h = At(heights, x, z); lowest = std::min(lowest, h); highest = std::max(highest, h); }
		return Sweep(heights, r);
	}

	int Width() const { return width; }
	int Height() const { return height; }
	float Cell() const { return SQUARE * step; }
	float Low() const { return low; }
	float Range() const { return range; }
	// two 16-bit channels a texel: the shade's height in the air (low + v * range), and its height over this ground (-REACH..REACH)
	const std::vector<std::uint16_t>& Texels() const { return texels; }
	float Over(int x, int z) const { return (texels[(static_cast<size_t>(z) * width + x) * 2 + 1] / 65535.0f * 2.0f - 1.0f) * REACH; }   // DESIGN: 16 bits
	float Ceiling(int x, int z) const { return low + texels[(static_cast<size_t>(z) * width + x) * 2] / 65535.0f * range; }               // DESIGN: 16 bits

private:
	float At(const float* heights, int x, int z) const { return heights[static_cast<size_t>(z) * step * srcW + static_cast<size_t>(x) * step]; }
	static std::uint16_t Pack(float v) { return static_cast<std::uint16_t>(std::clamp(v, 0.0f, 1.0f) * 65535.0f + 0.5f); }

	Rect Sweep(const float* heights, const Rect& r) {
		const int majors = alongX ? width : height, minors = alongX ? height : width;
		const int a0 = alongX ? r.x0 : r.z0, a1 = alongX ? r.x1 : r.z1, b0 = alongX ? r.z0 : r.x0, b1 = alongX ? r.z1 : r.x1;
		const int first = forward ? a0 : majors - 1 - a1, last = forward ? a1 : majors - 1 - a0;   // steps away from the sunward edge
		const int reach = static_cast<int>(std::ceil(std::min((highest - lowest + REACH) / drop, static_cast<float>(majors)))) + 1;
		const int from = std::max(0, first - reach), to = std::min(majors - 1, last + reach);
		// ray m stands at m + slant * i: the rays that touch the changed cells, one more on each side
		const float s0 = slant * first, s1 = slant * last;
		const int mLo = static_cast<int>(std::floor(b0 - std::max(s0, s1))) - 2, mHi = static_cast<int>(std::ceil(b1 - std::min(s0, s1))) + 2;
		constexpr float NONE = -1e9f;                       // DESIGN: no hill on this ray yet
		ray.assign(static_cast<size_t>(mHi - mLo + 1), NONE);
		Rect out;
		for (int i = from; i <= to; ++i) {
			const float shift = slant * i;
			const int k = static_cast<int>(std::floor(shift));
			const float f = shift - k;
			const int major = forward ? i : majors - 1 - i;
			for (float& c : ray) c -= drop;
			if (i >= first) {
				// corner j lies between ray j - k - 1 (at j - 1 + f) and ray j - k (at j + f)
				const int j0 = std::max(0, mLo + k + 1), j1 = std::min(minors - 1, mHi + k);
				for (int j = j0; j <= j1; ++j) {
					const float c = ray[j - k - 1 - mLo] * f + ray[j - k - mLo] * (1.0f - f);
					const int x = alongX ? major : j, z = alongX ? j : major;
					const float over = c - At(heights, x, z);
					std::uint16_t* t = &texels[(static_cast<size_t>(z) * width + x) * 2];
					const std::uint16_t air = Pack((c - low) / range), ground = Pack(over / (2.0f * REACH) + 0.5f);
					if (t[0] == air && t[1] == ground) continue;
					t[0] = air; t[1] = ground;
					out.Add(x, z);
				}
			}
			for (int m = mLo; m <= mHi; ++m) {
				const int j = std::clamp(m + k, 0, minors - 1), n = std::clamp(m + k + 1, 0, minors - 1);   // past the edge the ground goes on level
				const float a = alongX ? At(heights, major, j) : At(heights, j, major), b = alongX ? At(heights, major, n) : At(heights, n, major);
				ray[m - mLo] = std::max(ray[m - mLo], a + (b - a) * f);
			}
		}
		return out;
	}

	int width = 0, height = 0, step = 1, srcW = 0;
	bool alongX = true, forward = true;
	float slant = 0.0f, drop = 1.0f, low = 0.0f, range = 1.0f, lowest = 0.0f, highest = 0.0f;
	std::vector<std::uint16_t> texels;
	std::vector<float> ray;
};

} // namespace KT1::Core::HillShade
