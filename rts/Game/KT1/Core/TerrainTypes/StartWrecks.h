/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MapTerrain: wrecks a map starts with (the original's scenario WRECKAGE group, whose units become wrecks at game
// start). Engine-free: which rows of a map's "wrecks" list are placed, and at what value. Tested in Test/TerrainTypes.

#ifndef KT1_CORE_TERRAIN_TYPES_START_WRECKS_H
#define KT1_CORE_TERRAIN_TYPES_START_WRECKS_H

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::TerrainTypes {

// one wreck as the map's row gives it; the values are the wreck's own (the unit's cost and health already scaled)
// a row's amounts are the original's, for both data sets; the placement's are scaled (Core/Common/EcoScale.h)
struct StartWreck {
	std::string feature;   // a feature def name
	float x = 0, z = 0;    // world position
	int heading = 0;       // engine heading units
	float metal = 0, energy = 0, health = 0;   // health 0 = the feature def's own
};

// what the engine makes: the row's wreck with checked values
struct WreckPlacement {
	std::string feature;
	float x = 0, z = 0;
	int heading = 0;
	float metal = 0, energy = 0, health = 0;
};

// A wreck is placed when it names a feature, lies on the map (0 <= x < width, 0 <= z < depth) and its values are
// finite and not negative. A placed wreck starts at full value: its value is also its maximum. File order is kept
// (determinism); a refused row is skipped and counted in refused.
inline std::vector<WreckPlacement> PlanStartWrecks(const std::vector<StartWreck>& rows, float width, float depth,
	int* refused = nullptr) {
	std::vector<WreckPlacement> out;
	int bad = 0;
	for (const StartWreck& r : rows) {
		const bool finite = std::isfinite(r.x) && std::isfinite(r.z) && std::isfinite(r.metal) &&
			std::isfinite(r.energy) && std::isfinite(r.health);
		if (r.feature.empty() || !finite || r.x < 0 || r.z < 0 || r.x >= width || r.z >= depth || r.metal < 0 ||
			r.energy < 0 || r.health < 0) {
			++bad;
			continue;
		}
		out.push_back({r.feature, r.x, r.z, r.heading, Eco().Mass(r.metal), Eco().Energy(r.energy), r.health});
	}
	if (refused != nullptr) *refused = bad;
	return out;
}

} // namespace KT1::Core::TerrainTypes

#endif
