/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: a unit's picture (game/unitpics) as the interface shows it, in the build row, the queue, the selection and the unit card.
// No engine include.
// DESIGN (owner 2026-12-26: "Let's try adding a faint white shadow or glow around the perimeter, around the outside of those icons...
// make them look a little bit more visually distinct"): white light round the silhouette, not a box. The empty border is cut, so the unit is
// a tenth larger in the same cell. Made once, when the picture is loaded.

#ifndef KT1_CORE_HUD_KIT_UNIT_PICTURE_H
#define KT1_CORE_HUD_KIT_UNIT_PICTURE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace KT1::Core::HudKit::UnitPicture {

constexpr float GLOW = 0.45f;              // DESIGN: the light's opacity at the silhouette; the owner tunes this
constexpr float SPREAD = 1.7f;             // DESIGN: how solid the light stays near the silhouette
constexpr float REACH = 4.0f / 256.0f;     // DESIGN: a blur step's radius, share of the picture: the light fades within about 12 of 256 px
constexpr int PASSES = 3;                  // three box blurs are close to a Gaussian
constexpr float BORDER = 12.0f / 256.0f;   // DESIGN: cut from each side; the pictures leave 23 px or more empty
constexpr float SHARPEN = -0.7f;           // DESIGN: detail level bias. Shown at 43 to 114 px, the plain levels blend in half-size ones: the blur

inline bool Is(std::string_view path) { return path.find("unitpics/") != std::string_view::npos; }

struct Pixels {
	int width = 0, height = 0;
	std::vector<uint8_t> rgba;
};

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

// in: straight alpha, four bytes a pixel. out: the picture over its light, border cut, colour multiplied by alpha (as RmlUi blends)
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
	const int cutX = static_cast<int>(BORDER * width), cutY = static_cast<int>(BORDER * height);
	out.width = width - 2 * cutX;
	out.height = height - 2 * cutY;
	out.rgba.resize(static_cast<size_t>(out.width) * out.height * 4);
	for (int y = 0; y < out.height; ++y) {
		for (int x = 0; x < out.width; ++x) {
			const size_t from = static_cast<size_t>(y + cutY) * width + x + cutX, to = (static_cast<size_t>(y) * out.width + x) * 4;
			const float alpha = in[from * 4 + 3] / FULL;
			const float glow = std::clamp(light[from] * SPREAD, 0.0f, 1.0f) * GLOW * (1.0f - alpha);
			for (int c = 0; c < 3; ++c) out.rgba[to + c] = static_cast<uint8_t>(std::min(FULL, in[from * 4 + c] * alpha + glow * FULL + 0.5f));
			out.rgba[to + 3] = static_cast<uint8_t>(std::min(FULL, (alpha + glow) * FULL + 0.5f));
		}
	}
	return out;
}

} // namespace KT1::Core::HudKit::UnitPicture

#endif
