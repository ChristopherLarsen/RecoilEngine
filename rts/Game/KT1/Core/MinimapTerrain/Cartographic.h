/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The overview map's ground picture (coordinator 2027-01-01, in place of the original's green to white height ramp): the
// colours of the ground that is drawn, mixed from the same layers, masks and top layer as terrain_stack.frag with every
// layer's detail at its mean, as the ground looks from far up. Water takes the map's own water surface colour. One
// brightness for the whole map, then a ceiling, so that units and marks stand out on snow and on black rock alike. The
// original's contour bands stay, as thin lines. The light comes from the engine's shading texture when it is drawn: level ground
// in the sun is to show the brightness made here, so its share of that light is taken out of the picture beforehand.
#ifndef KT1_CORE_MINIMAP_TERRAIN_CARTOGRAPHIC_H
#define KT1_CORE_MINIMAP_TERRAIN_CARTOGRAPHIC_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace KT1::Core::MinimapTerrain {

using Colour = std::array<float, 3>;           // red, green, blue, 0 to 1

inline constexpr int BANDS = 20;               // the original's contour bands (terrain resource)
// The water line is the map's water elevation: our converter puts it at the engine's water plane (0). The original's
// deep line sits 2.5 map units (20 elmos) below it on nearly every map (scmap water elevations 17.5 / 15). The original
// builds the picture once and does not redraw it when the ground deforms; nor do we.
inline constexpr float DEEP_DEPTH = 20.0f;     // elmos: the original's surface minus deep elevation, 2.5 units x 8
inline constexpr float CONTOUR_DARKEN = 0.85f; // DESIGN: a band edge's brightness
inline constexpr float BRIGHT_PART = 0.9f;     // DESIGN: this share of the land is at most as bright as BRIGHT
inline constexpr float BRIGHT = 0.5f;          // DESIGN: brightness that share is brought to
inline constexpr float GAIN_MIN = 0.9f, GAIN_MAX = 1.5f;   // DESIGN: snow and dunes stay as light as they look from above, black rock the darkest
inline constexpr float KNEE = 0.55f, CEILING = 0.78f;      // DESIGN: above the knee brightness runs up to the ceiling, never past it

// minH, maxH: the map's height range; water: the water line; hasWater: some ground lies under it.
struct Levels { float minH, maxH, water; bool hasWater = true; };

inline float DeepLine(const Levels& lv) { return lv.hasWater ? lv.water - DEEP_DEPTH : lv.minH; }

// The contour band: BANDS equal bands from the deep line to the top; -1 at or under the deep line.
inline int Band(float h, const Levels& lv) {
	const float d = DeepLine(lv);
	if (lv.hasWater && h <= d) return -1;
	return std::clamp(static_cast<int>((h - d) / std::max(lv.maxH - d, 1e-3f) * BANDS), 0, BANDS - 1);
}

inline float Brightness(const Colour& c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }   // DESIGN: the eye's weights
inline Colour Mix(const Colour& a, const Colour& b, float t) {
	return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

// 8-bit RGBA, row z = 0 first
struct Image {
	int w = 0, h = 0;
	std::vector<std::uint8_t> rgba;
	bool Empty() const { return w <= 0 || h <= 0 || rgba.size() < static_cast<std::size_t>(w) * h * 4; }
	float At(int x, int z, int channel) const { return rgba[(static_cast<std::size_t>(z) * w + x) * 4 + channel] / 255.0f; }
};

// half the size at a time, each texel the mean of four, until no side is longer than `side`
inline Image Shrink(Image in, int side) {
	while (!in.Empty() && std::max(in.w, in.h) > std::max(side, 1)) {
		Image out{std::max(in.w / 2, 1), std::max(in.h / 2, 1), {}};
		out.rgba.resize(static_cast<std::size_t>(out.w) * out.h * 4);
		for (int z = 0; z < out.h; ++z) for (int x = 0; x < out.w; ++x) for (int c = 0; c < 4; ++c) {
			const int x0 = std::min(x * 2, in.w - 1), x1 = std::min(x0 + 1, in.w - 1), z0 = std::min(z * 2, in.h - 1), z1 = std::min(z0 + 1, in.h - 1);
			const auto at = [&](int px, int pz) { return static_cast<int>(in.rgba[(static_cast<std::size_t>(pz) * in.w + px) * 4 + c]); };
			out.rgba[(static_cast<std::size_t>(z) * out.w + x) * 4 + c] = static_cast<std::uint8_t>((at(x0, z0) + at(x1, z0) + at(x0, z1) + at(x1, z1) + 2) / 4);
		}
		in = std::move(out);
	}
	return in;
}

// u, v: 0 to 1 over the image, as a texture is read with linear filtering
inline std::array<float, 4> Sample(const Image& in, float u, float v, bool repeat) {
	const float fx = u * in.w - 0.5f, fz = v * in.h - 0.5f;
	const int x = static_cast<int>(std::floor(fx)), z = static_cast<int>(std::floor(fz));
	const auto fit = [repeat](int i, int n) { return repeat ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); };
	const int x0 = fit(x, in.w), x1 = fit(x + 1, in.w), z0 = fit(z, in.h), z1 = fit(z + 1, in.h);
	const float tx = fx - x, tz = fz - z;
	std::array<float, 4> out;
	for (int c = 0; c < 4; ++c) {
		const float a = in.At(x0, z0, c) * (1.0f - tx) + in.At(x1, z0, c) * tx, b = in.At(x0, z1, c) * (1.0f - tx) + in.At(x1, z1, c) * tx;
		out[c] = a * (1.0f - tz) + b * tz;
	}
	return out;
}

// What the ground is made of: every layer's mean colour (the base first), the masks of the others, and the top layer.
struct Ground {
	std::vector<Colour> layers;
	std::array<Image, 2> masks;      // RGBA: layers 1 to 4, then 5 to 8
	Image top;
	float topTile = 0.0f;            // elmos; 0: no top layer
	float topStrength = 0.0f;
	bool topBlends = false;          // true: laid over by its alpha; false: multiplied
	float sizeX = 0.0f, sizeZ = 0.0f;   // the map, elmos
};

// size x size colours, as terrain_stack.frag mixes them where only the layers' mean colour is left
inline std::vector<Colour> MixGround(const Ground& g, int size) {
	std::vector<Colour> out;
	if (g.layers.empty() || size <= 0) return out;
	const float texel = std::max(g.sizeX, g.sizeZ) / size;
	const std::array<Image, 2> masks{Shrink(g.masks[0], size), Shrink(g.masks[1], size)};
	const Image top = g.topTile > 0.0f ? Shrink(g.top, static_cast<int>(g.topTile / std::max(texel, 1e-3f))) : Image{};
	out.reserve(static_cast<std::size_t>(size) * size);
	for (int z = 0; z < size; ++z) for (int x = 0; x < size; ++x) {
		const float u = (x + 0.5f) / size, v = (z + 0.5f) / size;
		std::array<std::array<float, 4>, 2> w{};
		for (int m = 0; m < 2; ++m) if (!masks[m].Empty()) w[m] = Sample(masks[m], u, v, false);
		Colour c = g.layers[0];
		for (std::size_t k = 1; k < g.layers.size() && k <= 8; ++k) c = Mix(c, g.layers[k], w[(k - 1) / 4][(k - 1) % 4]);
		if (!top.Empty()) {
			const auto t = Sample(top, u * g.sizeX / g.topTile, v * g.sizeZ / g.topTile, true);
			if (g.topBlends) c = Mix(c, {t[0], t[1], t[2]}, t[3] * g.topStrength);
			else for (int i = 0; i < 3; ++i) c[i] *= 1.0f + (t[i] * 2.0f - 1.0f) * g.topStrength;
		}
		out.push_back(c);
	}
	return out;
}

// the same from a finished picture of the map (a map without layers)
inline std::vector<Colour> FromPicture(const Image& picture, int size) {
	std::vector<Colour> out;
	const Image in = Shrink(picture, size);
	if (in.Empty() || size <= 0) return out;
	out.reserve(static_cast<std::size_t>(size) * size);
	for (int z = 0; z < size; ++z) for (int x = 0; x < size; ++x) {
		const auto t = Sample(in, (x + 0.5f) / size, (z + 0.5f) / size, false);
		out.push_back({t[0], t[1], t[2]});
	}
	return out;
}

// One factor for the whole map, from its land.
inline float Gain(std::vector<float> brightness) {
	if (brightness.empty()) return 1.0f;
	const auto at = brightness.begin() + static_cast<std::ptrdiff_t>((brightness.size() - 1) * BRIGHT_PART);
	std::nth_element(brightness.begin(), at, brightness.end());
	return std::clamp(BRIGHT / std::max(*at, 1e-3f), GAIN_MIN, GAIN_MAX);
}
// the same hue, its brightness times the gain and under the ceiling
inline Colour Expose(const Colour& c, float gain) {
	const float y = Brightness(c) * gain;
	const float to = y <= KNEE ? y : KNEE + (CEILING - KNEE) * (1.0f - std::exp(-(y - KNEE) / (CEILING - KNEE)));
	const float k = y > 1e-4f ? gain * to / y : gain;
	return {std::min(c[0] * k, 1.0f), std::min(c[1] * k, 1.0f), std::min(c[2] * k, 1.0f)};
}

inline constexpr float SHADED_DEPTH = 10.0f;   // elmos: the shader fades its light out from the water line to this depth
inline constexpr float LIGHT_MIN = 0.5f;       // DESIGN: no more than twice as bright, on a map with hardly any light on level ground
// How bright the engine's shading texture (SMFShadingTextureFragProg.glsl) shows level ground that no hill shades.
// sunUp: the height of the direction to the sun, 0 to 1
inline float LevelLight(const Colour& ambient, const Colour& diffuse, float sunUp) {
	constexpr float INTENSITY = 210.0f / 255.0f;     // the shader's SMF_INTENSITY_MULT
	Colour c;
	for (int i = 0; i < 3; ++i) c[i] = std::clamp((ambient[i] + diffuse[i] * std::max(sunUp, 0.0f)) * INTENSITY, 0.0f, 1.0f);
	return std::clamp(Brightness(c), LIGHT_MIN, 1.0f);
}

// RGBA, row z = 0 first, size x size, from as many ground colours and a (w+1) x (h+1) corner height map. light: LevelLight.
inline std::vector<std::uint8_t> BuildImage(const std::vector<Colour>& ground, int size, const float* heights, int w, int h, float water, const Colour& surface, float light = 1.0f) {
	std::vector<std::uint8_t> img(static_cast<std::size_t>(std::max(size, 0)) * std::max(size, 0) * 4);
	if (!heights || w <= 0 || h <= 0 || size <= 0 || ground.size() != static_cast<std::size_t>(size) * size) return img;
	const int cw = w + 1;
	Levels lv{heights[0], heights[0], water};
	for (int i = 0; i < cw * (h + 1); ++i) { lv.minH = std::min(lv.minH, heights[i]); lv.maxH = std::max(lv.maxH, heights[i]); }
	lv.hasWater = lv.minH < water;
	const auto at = [&](int x, int z) {
		const int sx = std::clamp(x * w / std::max(size - 1, 1), 0, w), sz = std::clamp(z * h / std::max(size - 1, 1), 0, h);
		return heights[sz * cw + sx];
	};
	std::vector<float> land;
	for (int z = 0; z < size; ++z) for (int x = 0; x < size; ++x)
		if (!lv.hasWater || at(x, z) > water) land.push_back(Brightness(ground[static_cast<std::size_t>(z) * size + x]));
	const float gain = Gain(std::move(land));
	for (int z = 0; z < size; ++z) for (int x = 0; x < size; ++x) {
		const std::size_t i = static_cast<std::size_t>(z) * size + x;
		const float v = at(x, z);
		Colour c = Expose(ground[i], gain);
		const float lit = light + (1.0f - light) * std::clamp((water - v) / SHADED_DEPTH, 0.0f, 1.0f);
		for (float& part: c) part = std::min(part / lit, 1.0f);
		if (lv.hasWater && v <= water) c = Mix(c, surface, std::clamp((water - v) / DEEP_DEPTH, 0.0f, 1.0f));
		const int b = Band(v, lv);
		const bool edge = b >= 0 && ((x + 1 < size && Band(at(x + 1, z), lv) != b) || (z + 1 < size && Band(at(x, z + 1), lv) != b));
		for (int k = 0; k < 3; ++k) img[i * 4 + k] = static_cast<std::uint8_t>(std::clamp(c[k] * (edge ? CONTOUR_DARKEN : 1.0f), 0.0f, 1.0f) * 255.0f + 0.5f);
		img[i * 4 + 3] = 255;
	}
	return img;
}

} // namespace KT1::Core::MinimapTerrain

#endif
