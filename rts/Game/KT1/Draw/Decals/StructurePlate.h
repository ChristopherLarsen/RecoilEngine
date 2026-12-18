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
constexpr int SIDE = 256;          // DESIGN: mipmapped texture, shared by all structures of a faction
inline std::string Name(std::string_view code) {
	const char side = code.empty() ? 'A' : code.back();
	return std::string("kt1_base_") + (FACTIONS.find(side) == std::string_view::npos ? 'A' : side) + ".dds";
}

// First-minute 8: the pad follows the footprint, not the def's decal size. MARGIN is the solid
// paving left visible past each footprint edge; OPAQUE_RADIUS is where the texture's feather begins, so
// the quad's half side is (footprint half + MARGIN) / OPAQUE_RADIUS. Visual only: placement, spacing,
// pathing, adjacency and reach never read it.
constexpr float MARGIN = 4.0f;     // DESIGN: elmos, half a heightmap square on every side
constexpr float OPAQUE_RADIUS = 0.95f;    // DESIGN: normalised radius where the rim starts to feather out
constexpr float HalfSide(float footprintHalf) { return (std::max(footprintHalf, 0.0f) + MARGIN) / OPAQUE_RADIUS; }

// DESIGN: original KT1 paving. Staggered cast plates with recessed seams, per-plate tone, fine
// aggregate grain and corner fixings, inside a low bevelled curb with a short faction mark on
// each side. Corners are only lightly chamfered so the pad reads as the footprint's rectangle.
// Deterministic integer hashing: the same bytes on every machine.
inline uint32_t Hash(uint32_t x, uint32_t y, uint32_t salt) {
	uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ salt * 0xcb1ab31fu;
	h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
	return h;
}
inline float Hash01(uint32_t x, uint32_t y, uint32_t salt) { return (Hash(x, y, salt) & 0xffffu) * (1.0f / 65535.0f); }
// Value noise that wraps every `cells` cells, so the pattern tiles across mip levels.
inline float Noise(float x, float y, int cells, uint32_t salt) {
	const int ix = int(std::floor(x)), iy = int(std::floor(y));
	const float fx = x - ix, fy = y - iy;
	const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
	auto at = [&](int cx, int cy) { return Hash01(uint32_t(((cx % cells) + cells) % cells), uint32_t(((cy % cells) + cells) % cells), salt); };
	const float top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * sx;
	const float bot = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * sx;
	return top + (bot - top) * sy;
}

constexpr float CURB = 0.885f;     // DESIGN: inner edge of the curb
constexpr float PANELS = 4.0f;     // DESIGN: plates across the pad
using Texel = std::array<uint8_t, 4>;
inline Texel Sample(char side, int x, int y, bool normal) {
	const float u = (x + 0.5f) * (2.0f / SIDE) - 1;
	const float v = (y + 0.5f) * (2.0f / SIDE) - 1;
	const float a = std::abs(u), b = std::abs(v);
	const float hi = std::max(a, b), lo = std::min(a, b);
	const float d = std::max(hi, 0.5f * (a + b) + 0.06f);
	const bool curb = d > CURB;    // curb and its feathered outer rim
	const bool groove = d > CURB - 0.018f && d <= CURB;

	// Staggered plates: odd rows shift half a plate.
	const float pv = (v + 1) * 0.5f * PANELS;
	const int row = int(std::floor(pv));
	const float pu = (u + 1) * 0.5f * PANELS + ((row & 1) ? 0.5f : 0.0f);
	const int col = int(std::floor(pu));
	const float fu = pu - col, fv = pv - row;
	const float seamDist = std::min(std::min(fu, 1 - fu), std::min(fv, 1 - fv));
	const bool seam = !curb && !groove && seamDist < 0.022f;
	const float cu = std::min(fu, 1 - fu), cv = std::min(fv, 1 - fv);
	const bool fixing = !curb && !groove && std::hypot(cu - 0.09f, cv - 0.09f) < 0.028f;

	if (normal) {
		// Curb bevel falls away outward; seams are shallow V grooves; fixings are small domes.
		float nx = 0, ny = 0;
		if (d > OPAQUE_RADIUS - 0.04f && d <= 1.0f) {
			const float r = std::max(std::hypot(u, v), 0.001f);
			nx = 0.45f * u / r; ny = 0.45f * v / r;
		} else if (groove) {
			const float r = std::max(std::hypot(u, v), 0.001f);
			nx = -0.35f * u / r; ny = -0.35f * v / r;
		} else if (fixing) {
			nx = (cu - 0.09f) * 10; ny = (cv - 0.09f) * 10;
			nx *= (fu < 0.5f ? -1 : 1); ny *= (fv < 0.5f ? -1 : 1);
		}
		const float nz = std::sqrt(std::max(1.0f - nx * nx - ny * ny, 0.0f));
		return {uint8_t(128 + 127 * nx), uint8_t(128 + 127 * ny), uint8_t(128 + 127 * nz), 0};
	}

	const uint8_t alpha = uint8_t(214 * std::clamp((1.0f - d) / (1.0f - OPAQUE_RADIUS), 0.0f, 1.0f));
	if (curb && lo < 0.16f && d > CURB + 0.015f && d < OPAQUE_RADIUS - 0.015f) {
		switch (side) {   // restrained faction mark, centred on each side of the curb
			case 'X': return {170, 128, 80, alpha};
			case 'Y': return {112, 150, 128, alpha};
			case 'Z': return {138, 130, 164, alpha};
			default:  return {98, 146, 168, alpha};
		}
	}
	const float tx = (x + 0.5f) / SIDE, ty = (y + 0.5f) / SIDE;
	const uint32_t salt = uint32_t(side);
	const float grain = Noise(tx * 64, ty * 64, 64, salt) - 0.5f + 0.5f * (Noise(tx * 16, ty * 16, 16, salt + 7) - 0.5f);
	const float speck = Hash01(uint32_t(x), uint32_t(y), salt + 13) > 0.985f ? -10.0f : 0.0f;
	float light;
	if (curb) light = 84 + 10 * grain;
	else if (groove) light = 38;
	else if (seam) light = 44 + 6 * seamDist / 0.022f;
	else if (fixing) light = 96;
	else {
		const float plate = (Hash01(uint32_t(col & 3), uint32_t(row), salt + 3) - 0.5f) * 14;
		const float wear = (Noise(tx * 4, ty * 4, 4, salt + 21) - 0.5f) * 10;   // broad stains across plates
		light = 70 + plate + wear + 16 * grain + speck;
	}
	const int l = int(std::clamp(light, 0.0f, 245.0f));
	return {uint8_t(l), uint8_t(std::min(l + 4, 255)), uint8_t(std::min(l + 8, 255)), alpha};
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
