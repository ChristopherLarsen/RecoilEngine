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
	// bug-building-plate (owner 2026-12-19): as the original's tarmac, a plate is plain concrete with no pattern or relief,
	// near opaque inside and fading out over a soft rounded-square rim. Two plates side by side then overlap as one
	// continuous slab: the same colour over the same colour shows no seam, and the rims only add a little opacity.
	const float a = std::abs(u), b = std::abs(v);
	const float d = std::pow(std::pow(a, 6.0f) + std::pow(b, 6.0f), 1.0f / 6.0f);   // rounded square
	if (normal)
		return {128, 128, 255, 0};
	const float t = std::clamp((0.98f - d) / 0.30f, 0.0f, 1.0f);
	const float fade = t * t * (3 - 2 * t);
	// faint low-frequency mottle in plate space so the slab is not flat grey; small enough not to show at overlaps
	const float m = 0.5f + 0.25f * std::sin(u * 7.1f + v * 2.3f) * std::sin(v * 6.7f - u * 1.9f);
	const int tone = side == 'X' ? 4 : side == 'Z' ? -2 : side == 'Y' ? 1 : 0;   // barely-there faction tint
	const int light = 62 + int(6 * m);
	return {uint8_t(light + tone), uint8_t(light + 3), uint8_t(light + 5 - tone), uint8_t(232 * fade)};
}

// Playtest bug 3 (owner 2026-12-26; game repo docs/fx/CONCRETE.md): faction tarmac. When the game ships
// unittextures/kt1_tarmac_<F>.png (+ _normal), a placeholder plate draws that faction's tile in WORLD space and keeps
// only a soft mask of its own. Plates that overlap then read the same texel and lighting, so their union shows no seam,
// no doubled pattern and no z-fight; only coverage adds. Without the files the procedural pads above stay.
struct Tarmac {
	float period; // elmos one tile covers (DESIGN: the tiles are 512 px for 128 elmos)
	float core;   // mask: fully covered out to this fraction of the half-size, then a soft fade to the rim
	float rough;  // mask: how far the world-space grunge (tile alpha) pushes the fade in and out
	float shape;  // mask: superellipse exponent, 2 round .. 10 near square
};
inline char Side(std::string_view code) {
	const char side = code.empty() ? 'A' : code.back();
	return FACTIONS.find(side) == std::string_view::npos ? 'A' : side;
}
inline std::string TarmacName(char side) { return std::string("kt1_tarmac_") + side + ".png"; }
// DESIGN (bug 3), per faction style sheet: Human lumpy rounded square (CON-5/6), Arachnid ragged blob, Grey round, Hadean broken square.
// The original fades its tarmac over about half its width (Tar6x alpha: solid to 24 %, gone by 52 % of the side).
inline Tarmac TarmacOf(char side) {
	switch (side) {
		case 'X': return {128.0f, 0.50f, 0.65f,  2.6f};
		case 'Y': return {128.0f, 0.55f, 0.30f,  2.2f};
		case 'Z': return {128.0f, 0.55f, 0.45f,  5.0f};
		default:  return {128.0f, 0.55f, 0.55f,  4.0f};
	}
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
