/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::MatchStart {

struct Exhibit {
	std::string code;
	int def, width, depth;
	bool naval;
	int x = -1, z = -1;
};

// DESIGN: Showcase Tundra has four land sections and a southern channel
// centred 336 elmos from the edge. Pack the largest docks first across it.
inline void Arrange(std::vector<Exhibit>& units, int width, int depth) {
	constexpr int CELL = 16, SHORE = 336, HALF_CHANNEL = 256, LAND_STEP = 160;
	std::sort(units.begin(), units.end(), [](const Exhibit& a, const Exhibit& b) {
		if (a.naval != b.naval) return !a.naval;
		if (a.naval && a.depth != b.depth) return a.depth > b.depth;
		if (a.naval && a.width != b.width) return a.width > b.width;
		return a.code < b.code;
	});
	std::vector<int> skyline(std::max(0, width / CELL - 2));
	constexpr std::string_view factions = "AXYZ";
	const int section = width / int(factions.size());
	const int columns = section / LAND_STEP;
	int counts[factions.size()] = {};
	for (auto& u : units) {
		if (!u.naval) {
			const auto i = factions.find(u.code.back());
			const int group = i == factions.npos ? 0 : int(i);
			const int index = counts[group]++;
			if (columns == 0) continue;
			const int z = LAND_STEP * (1 + index / columns);
			if (z + LAND_STEP / 2 > depth - SHORE - HALF_CHANNEL) continue;
			u.x = group * section + section / 2 + (2 * (index % columns) + 1 - columns) * LAND_STEP / 2;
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

} // namespace KT1::Core::MatchStart
