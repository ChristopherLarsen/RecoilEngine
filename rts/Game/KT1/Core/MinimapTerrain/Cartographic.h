/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// engine-minimap-terrain (audit-minimap): the overview map is shaded from the heights, as in the original's cartographic
// view: a height colour ramp (deep water, water, shore, then land fading to white) with contour bands over the land.
#ifndef KT1_CORE_MINIMAP_TERRAIN_CARTOGRAPHIC_H
#define KT1_CORE_MINIMAP_TERRAIN_CARTOGRAPHIC_H

#include <algorithm>
#include <cstdint>
#include <vector>

namespace KT1::Core::MinimapTerrain {

struct Rgb { std::uint8_t r, g, b; };

// The original's defaults (terrain resource): five ramp colours, 20 contour bands, shade 16..255 (scale 239, bias 16).
inline constexpr Rgb ABYSS{0x0E, 0x3E, 0xFF};
inline constexpr Rgb DEEP{0x21, 0x5C, 0xFF};
inline constexpr Rgb SHORE{0x47, 0x85, 0xFF};
inline constexpr Rgb LOW{0x4C, 0x9D, 0x32};
inline constexpr Rgb HIGH{0xFF, 0xFF, 0xFF};
inline constexpr int BANDS = 20;
inline constexpr float SHADE_SCALE = 239.0f;
inline constexpr float SHADE_BIAS = 16.0f;
// The water line is the map's water elevation: our converter puts it at the engine's water plane (0). The original's
// deep line sits 2.5 map units (20 elmos) below it on nearly every map (scmap water elevations 17.5 / 15). The original
// builds the picture once and does not redraw it when the ground deforms; nor do we.
inline constexpr float DEEP_DEPTH = 20.0f;     // elmos: the original's surface minus deep elevation, 2.5 units x 8
inline constexpr float CONTOUR_DARKEN = 0.7f;  // DESIGN: a band edge's brightness, how the shade reaches the picture

// minH, maxH: the map's height range; water: the water line; hasWater: some ground lies under it.
struct Levels { float minH, maxH, water; bool hasWater = true; };

inline Rgb Blend(Rgb a, Rgb b, float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	auto m = [t](std::uint8_t x, std::uint8_t y) { return static_cast<std::uint8_t>(x + (y - x) * t + 0.5f); };
	return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

inline float DeepLine(const Levels& lv) { return lv.hasWater ? lv.water - DEEP_DEPTH : lv.minH; }
inline float Surface(const Levels& lv) { return lv.hasWater ? lv.water : lv.minH; }

// The ramp's colour at a height, as the original's: at or under the deep line the first colour, up to the water line
// the third, then the land fades from the fourth to white. The second colour is never reached there either.
inline Rgb RampColour(float h, const Levels& lv) {
	if (lv.hasWater && h <= DeepLine(lv)) return ABYSS;
	if (lv.hasWater && h <= lv.water) return SHORE;
	const float s = Surface(lv);
	return Blend(LOW, HIGH, (h - s) / std::max(lv.maxH - s, 1e-3f));
}

// The contour band: BANDS equal bands from the deep line to the top; -1 at or under the deep line.
inline int Band(float h, const Levels& lv) {
	const float d = DeepLine(lv);
	if (lv.hasWater && h <= d) return -1;
	return std::clamp(static_cast<int>((h - d) / std::max(lv.maxH - d, 1e-3f) * BANDS), 0, BANDS - 1);
}

// The original's contour shade of a band: its ceiling over the span, mapped into [16, 255].
inline int BandShade(int band) {
	if (band < 0) return 0;
	const float ceiling = static_cast<float>(band + 1) / BANDS;
	return std::clamp(static_cast<int>(ceiling * SHADE_SCALE + SHADE_BIAS), 16, 255);
}

// RGBA, row z = 0 first, from a (w+1) x (h+1) corner height map sampled to outW x outH.
inline std::vector<std::uint8_t> BuildImage(const float* heights, int w, int h, int outW, int outH, float water) {
	std::vector<std::uint8_t> img(static_cast<size_t>(outW) * outH * 4);
	if (!heights || w <= 0 || h <= 0 || outW <= 0 || outH <= 0) return img;
	const int cw = w + 1;
	Levels lv{heights[0], heights[0], water};
	for (int i = 0; i < cw * (h + 1); ++i) { lv.minH = std::min(lv.minH, heights[i]); lv.maxH = std::max(lv.maxH, heights[i]); }
	lv.hasWater = lv.minH < water;
	auto at = [&](int x, int z) {
		const int sx = std::clamp(x * w / std::max(outW - 1, 1), 0, w), sz = std::clamp(z * h / std::max(outH - 1, 1), 0, h);
		return heights[sz * cw + sx];
	};
	for (int z = 0; z < outH; ++z) {
		for (int x = 0; x < outW; ++x) {
			const float v = at(x, z);
			Rgb c = RampColour(v, lv);
			const int b = Band(v, lv);
			const bool edge = b >= 0 && ((x + 1 < outW && Band(at(x + 1, z), lv) != b) || (z + 1 < outH && Band(at(x, z + 1), lv) != b));
			if (edge) c = Blend({0, 0, 0}, c, CONTOUR_DARKEN);
			std::uint8_t* p = &img[(static_cast<size_t>(z) * outW + x) * 4];
			p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = 255;
		}
	}
	return img;
}

} // namespace KT1::Core::MinimapTerrain

#endif
