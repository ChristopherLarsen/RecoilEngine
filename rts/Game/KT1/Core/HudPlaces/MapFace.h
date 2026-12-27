/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The engine's map inside its Bulkhead frame: a cut corner of the frame is cut off the map too, along the same line.
// No engine include: tested engine-free (Test/HudPlaces/PlacesTest.cpp).

#ifndef KT1_CORE_HUD_PLACES_MAP_FACE_H
#define KT1_CORE_HUD_PLACES_MAP_FACE_H

#include <algorithm>
#include <array>

namespace KT1::Core::HudPlaces {

constexpr float MAP_CUT = 12.5f;         // DESIGN (the mock-up's trim): dp off the map's corner, for a frame 6 wide with 18 off its own

struct MapFace {
	std::array<bool, 4> cut{};           // top left, top right, bottom right, bottom left
	float length = 0;                    // pixels off both sides of a cut corner

	using Point = std::array<float, 2>;
	// three quads that cover the map, from 0 to 1 with y up: below, between and above the cut corners
	std::array<std::array<Point, 4>, 3> Strips(float width, float height) const {
		const float x = width > 0.0f ? std::clamp(length / width, 0.0f, 0.5f) : 0.0f, y = height > 0.0f ? std::clamp(length / height, 0.0f, 0.5f) : 0.0f;
		const auto in = [&](int corner) { return cut[corner] ? x : 0.0f; };
		return {{
			{{{in(3), 0.0f}, {1.0f - in(2), 0.0f}, {1.0f, y}, {0.0f, y}}},
			{{{0.0f, y}, {1.0f, y}, {1.0f, 1.0f - y}, {0.0f, 1.0f - y}}},
			{{{0.0f, 1.0f - y}, {1.0f, 1.0f - y}, {1.0f - in(1), 1.0f}, {in(0), 1.0f}}},
		}};
	}
};

} // namespace KT1::Core::HudPlaces

#endif
