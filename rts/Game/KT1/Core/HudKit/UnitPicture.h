/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: a unit's picture (game/unitpics) as the interface shows it, in the build row, the queue, the selection and the unit card.
// No engine include.
// DESIGN (owner 2026-12-26: "Let's try adding a faint white shadow or glow around the perimeter, around the outside of those icons...
// make them look a little bit more visually distinct"): white light round the silhouette, not a box.
// Owner 2026-12-31 (playtest 1290, 38): dark pictures are brightened, each by its own measured brightness, and the empty border is cut to
// the unit, which nearly fills its cell. Made once, when the picture is loaded: the files stay as the model repo renders them, so no
// picture is brightened twice and every later one gets the same.

#ifndef KT1_CORE_HUD_KIT_UNIT_PICTURE_H
#define KT1_CORE_HUD_KIT_UNIT_PICTURE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace KT1::Core::HudKit::UnitPicture {

constexpr float GLOW = 0.45f;              // DESIGN: the light's opacity at the silhouette; the owner tunes this
constexpr float SPREAD = 1.7f;             // DESIGN: how solid the light stays near the silhouette
constexpr float REACH = 4.0f / 256.0f;     // DESIGN: a blur step's radius, share of the picture: the light fades within about 12 of 256 px
constexpr int PASSES = 3;                  // three box blurs are close to a Gaussian
constexpr float MARGIN = 8.0f / 256.0f;    // DESIGN: left round the unit, for its light; the pictures leave 23 px or more empty
constexpr int SEEN = 12;                   // DESIGN: the least opacity that counts as the unit, of 255
// DESIGN: the owner's choice A was gamma 0.62, gain 1.08 and a little more colour on the Human units; these give them the same
constexpr float BRIGHT = 116.0f;           // the average brightness a dark picture is brought to, gain included, of 255; a brighter one stays as it is
constexpr float STRONGEST = 0.52f;         // the strongest gamma: the black race stays dark, and its dark parts do not turn to fog
constexpr float FULL_LIFT = 0.38f;         // 1 - gamma at which gain and colour are whole
constexpr float GAIN = 1.08f, COLOUR = 0.16f;
constexpr float TOP = 245.0f;              // the gain stops where the brightest hundredth would reach this: nothing burns out
constexpr float SHARPEN = -0.7f;           // DESIGN: detail level bias. Shown at 43 to 114 px, the plain levels blend in half-size ones: the blur

inline bool Is(std::string_view path) { return path.find("unitpics/") != std::string_view::npos; }

struct Pixels {
	int width = 0, height = 0;
	std::vector<uint8_t> rgba;
};

constexpr float Luminance(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }

// how one picture is brightened: a curve for each colour value, then a little more colour
struct Level {
	float gamma = 1.0f, gain = 1.0f, colour = 1.0f;
	bool None() const { return gamma >= 1.0f; }
};
inline Level Measure(const uint8_t* in, int width, int height) {
	std::array<float, 256> share{};
	size_t count = 0;
	for (size_t i = 0, n = static_cast<size_t>(width) * height; i < n; ++i) {
		const uint8_t* p = in + i * 4;
		if (p[3] < 128) continue;            // the edge's half-clear pixels are the background's
		share[std::min(255, static_cast<int>(Luminance(p[0], p[1], p[2]) + 0.5f))] += 1.0f;
		++count;
	}
	Level out;
	if (count == 0) return out;
	for (float& s: share) s /= static_cast<float>(count);
	const auto mean = [&](float gamma) {
		float sum = 0.0f;
		for (int v = 1; v < 256; ++v) sum += share[v] * std::pow(v / 255.0f, gamma);
		return sum * 255.0f;
	};
	if (mean(1.0f) >= BRIGHT) return out;
	int brightest = 0;
	for (float sum = share[0]; brightest < 255 && sum < 0.99f; ) sum += share[++brightest];
	const auto lift = [](float gamma) { return std::min(1.0f, (1.0f - gamma) / FULL_LIFT); };
	const auto gain = [&](float gamma) {
		const float top = 255.0f * std::pow(std::max(1, brightest) / 255.0f, gamma);
		return std::max(1.0f, std::min(1.0f + (GAIN - 1.0f) * lift(gamma), TOP / top));
	};
	float low = STRONGEST, high = 1.0f;      // the gain counts toward the goal: a darker picture never ends above a brighter one
	for (int i = 0; i < 12; ++i) {           // DESIGN: to 1/8000
		const float middle = (low + high) / 2;
		(mean(middle) * gain(middle) > BRIGHT ? low : high) = middle;
	}
	out.gamma = (low + high) / 2;
	out.gain = gain(out.gamma);
	out.colour = 1.0f + COLOUR * lift(out.gamma);
	return out;
}

// the square that holds the unit and its margin, inside the picture; an empty picture: all of it
struct Window { int x = 0, y = 0, side = 0; };
inline Window Frame(const uint8_t* in, int width, int height) {
	int left = width, right = -1, top = height, bottom = -1;
	for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
		if (in[(static_cast<size_t>(y) * width + x) * 4 + 3] <= SEEN) continue;
		left = std::min(left, x);
		right = std::max(right, x);
		top = std::min(top, y);
		bottom = y;
	}
	const int most = std::min(width, height);
	if (right < 0) return {(width - most) / 2, (height - most) / 2, most};
	const int margin = static_cast<int>(MARGIN * most + 0.5f);
	const int side = std::min(most, std::max(right - left, bottom - top) + 1 + 2 * margin);
	return {std::clamp((left + right + 1 - side) / 2, 0, width - side), std::clamp((top + bottom + 1 - side) / 2, 0, height - side), side};
}

// one blur along a line of n values, step apart
inline void Blur(std::vector<float>& v, size_t first, size_t step, int n, int radius, std::vector<float>& line) {
	line.resize(n);
	for (int i = 0; i < n; ++i) line[i] = v[first + i * step];
	float sum = 0.0f;
	for (int i = 0; i < std::min(radius, n); ++i) sum += line[i];
	for (int i = 0; i < n; ++i) {
		if (i + radius < n) sum += line[i + radius];
		if (i - radius - 1 >= 0) sum -= line[i - radius - 1];
		v[first + i * step] = sum / static_cast<float>(2 * radius + 1);
	}
}

// in: straight alpha, four bytes a pixel. out: the picture, brightened, over its light, border cut, colour multiplied by alpha (as RmlUi blends)
inline Pixels WithGlow(const uint8_t* in, int width, int height) {
	Pixels out;
	if (in == nullptr || width <= 0 || height <= 0) return out;
	constexpr float FULL = 255.0f;
	std::vector<float> light(static_cast<size_t>(width) * height), line;
	for (size_t i = 0; i < light.size(); ++i) light[i] = in[i * 4 + 3] / FULL;
	const int radius = std::max(1, static_cast<int>(REACH * width + 0.5f));
	for (int pass = 0; pass < PASSES; ++pass) {
		for (int y = 0; y < height; ++y) Blur(light, static_cast<size_t>(y) * width, 1, width, radius, line);
		for (int x = 0; x < width; ++x) Blur(light, x, width, height, radius, line);
	}
	const auto level = Measure(in, width, height);
	std::array<float, 256> curve;
	for (int v = 0; v < 256; ++v) curve[v] = level.None() ? v : FULL * std::pow(v / FULL, level.gamma) * level.gain;
	const auto frame = Frame(in, width, height);
	out.width = out.height = frame.side;
	out.rgba.resize(static_cast<size_t>(out.width) * out.height * 4);
	for (int y = 0; y < out.height; ++y) {
		for (int x = 0; x < out.width; ++x) {
			const size_t from = static_cast<size_t>(y + frame.y) * width + x + frame.x, to = (static_cast<size_t>(y) * out.width + x) * 4;
			const float alpha = in[from * 4 + 3] / FULL;
			const float glow = std::clamp(light[from] * SPREAD, 0.0f, 1.0f) * GLOW * (1.0f - alpha);
			const float grey = Luminance(curve[in[from * 4]], curve[in[from * 4 + 1]], curve[in[from * 4 + 2]]);
			for (int c = 0; c < 3; ++c) {
				const float colour = std::clamp(grey + (curve[in[from * 4 + c]] - grey) * level.colour, 0.0f, FULL);
				out.rgba[to + c] = static_cast<uint8_t>(std::min(FULL, colour * alpha + glow * FULL + 0.5f));
			}
			out.rgba[to + 3] = static_cast<uint8_t>(std::min(FULL, (alpha + glow) * FULL + 0.5f));
		}
	}
	return out;
}

} // namespace KT1::Core::HudKit::UnitPicture

#endif
