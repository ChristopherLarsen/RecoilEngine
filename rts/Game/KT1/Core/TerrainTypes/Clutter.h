/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: where the ground clutter stands (SceneDress): which small model a map cell holds, and how it is turned and sized.
// The same cell always gives the same item. Look only; every value here is DESIGN.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace KT1::Core::Clutter {

constexpr float CELL = 48.0f;          // DESIGN: one item per cell at most, elmos
constexpr float RADIUS = 900.0f;       // DESIGN: distance from the camera, elmos
constexpr int KINDS = 2;               // DESIGN: tufts, then pebbles
constexpr int SHAPES = 2;              // DESIGN: models of each
constexpr int MODELS = KINDS * SHAPES;
constexpr int MAX_TRIANGLES[KINDS] = {24, 12};   // DESIGN: per tuft, per pebble; a larger model is not drawn
constexpr int MAX_ITEMS = 1024;        // DESIGN: per frame; about 275 fit the radius

struct Item {
	int model = 0;                     // kind * SHAPES + shape
	float x = 0, z = 0;
	float scale = 1;                   // of the model as made
	float turn = 0;                    // radians
	float shade = 1;                   // brightness
};

inline uint32_t Hash(int x, int z) {
	uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(z) * 19349663u;   // DESIGN: spatial hash
	h ^= h >> 13;                                                                              // DESIGN
	h *= 1274126177u;                                                                          // DESIGN
	return h ^ (h >> 16);                                                                      // DESIGN
}
inline float Unit01(uint32_t h, int shift) { return static_cast<float>((h >> shift) & 255u) / 255.0f; }   // DESIGN: a byte

// false: the cell is empty
inline bool ItemOf(int cx, int cz, Item& out) {
	const uint32_t h = Hash(cx, cz);
	if ((h & 3u) != 0u) return false;                                  // DESIGN: one cell in four holds something
	const int kind = (h & 4u) != 0u ? 0 : 1;                           // DESIGN: half tufts, half pebbles
	out.model = kind * SHAPES + static_cast<int>((h >> 3) & 1u);       // DESIGN: either shape
	out.x = (static_cast<float>(cx) + Unit01(h, 8)) * CELL;            // DESIGN: byte
	out.z = (static_cast<float>(cz) + Unit01(h, 16)) * CELL;           // DESIGN: byte
	out.scale = 0.75f + 0.5f * Unit01(h, 24);                          // DESIGN: 0.75 to 1.25
	const uint32_t g = Hash(cz + 7919, cx - 104729);                   // DESIGN: a second draw, free of the first
	out.turn = 6.2831853f * Unit01(g, 8);                              // DESIGN: a full turn
	out.shade = 0.85f + 0.3f * Unit01(g, 16);                          // DESIGN: 0.85 to 1.15
	return true;
}

// the files: objects3d/clutter/tuft_1.s3o, tuft_2, pebble_1, pebble_2; one texture for each map setting
inline std::string ModelFile(int model) {
	return std::string(model / SHAPES == 0 ? "clutter/tuft_" : "clutter/pebble_") + static_cast<char>('1' + model % SHAPES) + ".s3o";
}
inline std::string TextureFile(std::string_view biome) { return "unittextures/ta_" + std::string(biome) + "_clutter_tex1.dds"; }

// DESIGN (owner 2026-12-26: pebbles only where grass makes no sense): the moon and the two lava settings
inline bool Grows(std::string_view biome) { return biome != "lunar" && biome != "ember" && biome != "vesuv"; }

} // namespace KT1::Core::Clutter
