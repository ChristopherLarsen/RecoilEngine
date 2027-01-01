/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::MatchStart {

struct Exhibit {
	std::string code;
	int def, width, depth;
	bool naval;
	int section = 0;                          // on land: one for each race, from the west
	int x = -1, z = -1;
};

// DESIGN (owner 2026-12-26, playtest bug 37): the field the land exhibits stand on ends this far from the southern edge, before the
// ground falls to the channel. It is made flat: a structure stands upright, so on rolling ground one side of a low base is buried.
constexpr int FIELD_END = 880;

// DESIGN: Showcase Tundra has four land sections and a southern channel
// centred 336 elmos from the edge. Pack the largest docks first across it.
inline void Arrange(std::vector<Exhibit>& units, int width, int depth) {
	constexpr int CELL = 16, SHORE = 336, HALF_CHANNEL = 272, LAND_STEP = 160, LAND_GAP = 8;
	std::sort(units.begin(), units.end(), [](const Exhibit& a, const Exhibit& b) {
		if (a.naval != b.naval) return !a.naval;
		if (a.naval && a.depth != b.depth) return a.depth > b.depth;
		if (a.naval && a.width != b.width) return a.width > b.width;
		return a.code < b.code;
	});
	std::vector<int> skyline(std::max(0, width / CELL - 2));
	constexpr int SECTIONS = 4;               // DESIGN: the races
	const int section = width / SECTIONS;
	const int columns = section / LAND_STEP;
	std::vector<std::vector<bool>> taken(SECTIONS);   // each section's places, row by row
	for (auto& u : units) {
		if (!u.naval) {
			const int group = std::clamp(u.section, 0, SECTIONS - 1);
			if (columns == 0) continue;
			// a model wider than one place takes a square of them
			const int side = std::clamp((std::max(u.width, u.depth) + LAND_GAP + LAND_STEP - 1) / LAND_STEP, 1, columns);
			auto& places = taken[group];
			const auto free = [&](int column, int row) {
				if (places.size() < size_t((row + side) * columns)) places.resize((row + side) * columns);
				for (int r = row; r < row + side; ++r)
					for (int c = column; c < column + side; ++c) if (places[r * columns + c]) return false;
				return true;
			};
			int column = 0, row = 0;
			while (!free(column, row)) if (++column + side > columns) { column = 0; ++row; }
			for (int r = row; r < row + side; ++r)
				for (int c = column; c < column + side; ++c) places[r * columns + c] = true;
			const int z = LAND_STEP * (1 + row) + (side - 1) * LAND_STEP / 2;
			if (z + side * LAND_STEP / 2 > depth - FIELD_END) continue;
			u.x = group * section + section / 2 + (2 * column + side - columns) * LAND_STEP / 2;
			u.z = z;
			continue;
		}
		const int span = std::max(5, (u.width + CELL - 1) / CELL + 1);  // DESIGN: at least five cells, one for spacing
		const int length = std::max(5 * CELL, u.depth + CELL);
		int best = 2 * HALF_CHANNEL + 1, at = -1;
		for (int i = 0; i + span <= int(skyline.size()); ++i) {
			const int h = *std::max_element(skyline.begin() + i, skyline.begin() + i + span);
			if (h < best) { best = h; at = i; }
		}
		if (at < 0 || best + length > 2 * HALF_CHANNEL) continue;
		std::fill_n(skyline.begin() + at, span, best + length);
		u.x = (at + 1) * CELL + span * CELL / 2;
		u.z = depth - SHORE - HALF_CHANNEL + best + length / 2;
	}
}

// DESIGN (owner 2026-12-19: "Boats should be floating on the water, not at the bottom of the sea"): submarines start at
// their dive depth (MOV-011 v5), 12 to 16 elmos down in a channel 40 deep, so in the gallery they looked sunk. The gallery
// alone gives each such hull one surface order when it places it; a match keeps the start layer of the definition.
inline bool GalleryRaises(bool submersible, bool submerged) { return submersible && submerged; }

// Where an exhibit of the water strip stands once every hull has had time to rise. A structure of the sea bed (it needs
// water and does not float) belongs on the floor; everything else belongs at the surface (height 0).
constexpr float RISE_SECONDS = 14.0f;    // DESIGN: longer than the slowest hull's whole dive time (12.8 s)
enum class Berth { Afloat, SeaBed, Sunk };
inline Berth BerthOf(float y, float floor, bool seaBed) {
	constexpr float NEAR_ENOUGH = 0.5f;   // DESIGN: elmos
	if (seaBed) return std::fabs(y - floor) <= NEAR_ENOUGH ? Berth::SeaBed : Berth::Sunk;
	return std::fabs(y) <= NEAR_ENOUGH ? Berth::Afloat : Berth::Sunk;
}

} // namespace KT1::Core::MatchStart
