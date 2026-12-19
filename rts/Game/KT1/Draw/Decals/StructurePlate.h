/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_STRUCTURE_PLATE_H
#define KT1_STRUCTURE_PLATE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace KT1::FxDecals::Plate {

// RND-006 R5, single-detail models. Both layers share the same quad.
constexpr float COLOUR = 0.75f;     // PARITY:G0-DRAWZOOM-v4 structure_plate.colour_factor_single_level
constexpr float RELIEF = 0.225f;    // PARITY:G0-DRAWZOOM-v4 structure_plate.relief_factor_single_level
constexpr float ReliefCut(float colourCut) { return colourCut * (RELIEF / COLOUR); }

// 20-062: build a small set of original pads once in the atlas. Only the explicit
// placeholder uses these. Real texture names still load their own image pair.
constexpr std::string_view PLACEHOLDER = "kt_plate_placeholder.dds";
constexpr std::string_view FACTIONS = "AXYZ";
constexpr int SIDE = 128;          // DESIGN: mipmapped texture, shared by all structures of a faction
inline std::string Name(std::string_view code) {
	const char side = code.empty() ? 'A' : code.back();
	return std::string("kt1_base_") + (FACTIONS.find(side) == std::string_view::npos ? 'A' : side) + ".dds";
}

// DESIGN: brushed panels with clipped corners, recessed joins and inset colour strips.
// The outer rim falls away to a transparent border so the ground shows between sites.
using Texel = std::array<uint8_t, 4>;
inline Texel Sample(char side, int x, int y, bool normal) {
	const float u = (x + 0.5f) * (2.0f / SIDE) - 1;
	const float v = (y + 0.5f) * (2.0f / SIDE) - 1;
	const float a = std::abs(u), b = std::abs(v);
	const float hi = std::max(a, b), lo = std::min(a, b);
	const float cut = side == 'X' ? 1.38f : side == 'Z' ? 1.50f : 1.64f;
	const float d = side == 'Y' ? std::hypot(a, b) : std::max(hi, 0.5f * (a + b + 2 - cut));
	const float seam = std::min(lo, std::abs(hi - 0.5f));
	const bool rim = d > 0.78f && d < 0.85f;
	const bool stripe = rim && lo > 0.14f && lo < 0.39f;
	if (normal) {
		const float slope = d > 0.85f && d < 0.91f ? 0.48f : d > 0.73f && d < 0.78f ? -0.36f : 0;
		const float s = slope / std::max(std::hypot(u, v), 0.001f);
		return {uint8_t(128 + 127 * u * s), uint8_t(128 + 127 * v * s),
		        uint8_t(128 + 127 * std::sqrt(1.0f - slope * slope)), 0};
	}
	// bug-building-plate (owner 2026-12-19): like the original's tarmac, the plate blends into the ground over a wide soft rim
	// (smoothstep from d 0.62 to 0.98) instead of a hard edge, so neighbouring plates merge; the inset strips are muted.
	const float t = std::clamp((0.98f - d) / 0.36f, 0.0f, 1.0f);
	const float fade = t * t * (3 - 2 * t);
	if (stripe) {
		const uint8_t sa = uint8_t(120 * fade);
		switch (side) {
			case 'X': return {150, 122, 88, sa};
			case 'Y': return {112, 136, 124, sa};
			case 'Z': return {128, 124, 146, sa};
			default:  return {98, 128, 142, sa};
		}
	}
	const int light = d > 0.91f ? 40 : rim ? 80 : seam < 0.012f || std::abs(d - 0.71f) < 0.018f ? 48 : 67;
	return {uint8_t(light), uint8_t(light + 6), uint8_t(light + 10), uint8_t(170 * fade)};
}

template<class Bitmap, class Atlas>
void Populate(Atlas& atlas) {
	Bitmap image;
	image.Alloc(SIDE, SIDE, 4);
	for (char side: FACTIONS) {
		for (bool normal: {false, true}) {
			auto* dst = image.GetRawMem();
			for (int y = 0; y < SIDE; ++y) for (int x = 0; x < SIDE; ++x) {
				const auto pixel = Sample(side, x, y, normal);
				dst = std::copy(pixel.begin(), pixel.end(), dst);
			}
			const std::string name = std::string("kt1_base_") + side + (normal ? "_normal.dds" : ".dds");
			atlas.AddTexFromBitmap(name, image, name);
		}
	}
}
} // namespace KT1::FxDecals::Plate
#endif
