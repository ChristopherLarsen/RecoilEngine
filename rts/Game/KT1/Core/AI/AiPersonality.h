/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: the missing AI types (port 14-027): random picks one of the playable styles; adaptive picks a style
// from the map. Pure; the lobby or brain resolves the type to a style before the game starts.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace KT1::Core::AI::Personality {

struct MapInfo {
	float size = 512;          // map side in map units
	float waterShare = 0;      // 0..1 of the map under water
	int players = 2;
};

struct Values {
	float smallMap = 256;      // DESIGN: at or below this side a map counts as small
	float waterMap = 0.5f;     // DESIGN: at or above this water share the map counts as naval
};

// "random": a uniform pick by a synced seed; empty list gives ""
std::string PickRandom(const std::vector<std::string>& styles, uint32_t seed);
// "adaptive": small land maps rush, naval maps go tech, large maps turtle-and-tech, else the standard style
std::string PickAdaptive(const MapInfo& m, const Values& v = {});
// resolve any type name: random and adaptive resolve, others pass through
std::string Resolve(const std::string& type, const std::vector<std::string>& styles, const MapInfo& m, uint32_t seed);

} // namespace KT1::Core::AI::Personality
