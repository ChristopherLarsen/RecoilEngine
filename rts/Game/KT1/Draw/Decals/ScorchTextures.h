/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The scorch marks of a map's biome in the decal atlas. Engine-free. The atlas names the entries of graphics.scars
// (gamedata/resources.lua) mainscar_1, mainscar_2, ... in order: the first five biomes' marks lead the list; lunar's were
// added at its end, because map files name the slots between by number.

#ifndef KT1_DRAW_SCORCH_TEXTURES_H
#define KT1_DRAW_SCORCH_TEXTURES_H

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::FxDecals {

struct ScorchSlots {
	std::string_view biome;
	int first;                                   // the mainscar number of its first mark
};
inline constexpr int SCARS_PER_BIOME = 4;        // DESIGN: graphics.scars
inline constexpr ScorchSlots SCORCH_SLOTS[] = {  // DESIGN: graphics.scars; tools/map/test_map_decals.py in the game checks the same slots
	{"meadow", 1}, {"tundra", 5}, {"dunes", 9}, {"badlands", 13}, {"ember", 17}, {"lunar", 174}};

// The biome's marks that the atlas has. An unknown biome, or one whose marks an older package lacks, takes the first's.
inline std::vector<std::string> ScorchTextures(std::string_view biome, const std::vector<std::string>& known) {
	const auto marksFrom = [&known](int first) {
		std::vector<std::string> marks;
		for (int k = 0; k < SCARS_PER_BIOME; ++k) {
			std::string name = "mainscar_" + std::to_string(first + k);
			if (std::find(known.begin(), known.end(), name) != known.end()) marks.push_back(std::move(name));
		}
		return marks;
	};
	for (const ScorchSlots& s : SCORCH_SLOTS) {
		if (s.biome != biome) continue;
		if (auto marks = marksFrom(s.first); !marks.empty()) return marks;
		break;
	}
	return marksFrom(SCORCH_SLOTS[0].first);
}

// The biome's craters that the atlas has (game tools/fx/make_crater_textures.py), each with its <name>_normal.
inline std::vector<std::string> CraterTextures(std::string_view biome, const std::vector<std::string>& known) {
	std::vector<std::string> craters;
	const std::string stem = "fx_crater_" + std::string(biome.empty() ? SCORCH_SLOTS[0].biome : biome) + "_";
	for (const char* number : {"1", "2"})     // DESIGN: two a biome
		if (std::find(known.begin(), known.end(), stem + number) != known.end()) craters.push_back(stem + number);
	return craters;
}

} // namespace KT1::FxDecals

#endif
