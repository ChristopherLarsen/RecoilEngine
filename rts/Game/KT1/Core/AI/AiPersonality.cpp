/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core: random and adaptive AI types (port 14-027).

#include "Game/KT1/Core/AI/AiPersonality.h"

namespace KT1::Core::AI::Personality {

std::string PickRandom(const std::vector<std::string>& styles, uint32_t seed)
{
	if (styles.empty()) return "";
	uint32_t h = seed * 2654435761u;   // DESIGN: Knuth multiplicative mix so close seeds spread
	return styles[(h >> 8) % styles.size()];
}

std::string PickAdaptive(const MapInfo& m, const Values& v)
{
	if (m.waterShare >= v.waterMap) return "tech";
	if (m.size <= v.smallMap) return "early attack";
	if (m.size >= v.smallMap * 4) return "defensive";   // DESIGN: four times the small side counts as large
	return "standard";
}

std::string Resolve(const std::string& type, const std::vector<std::string>& styles, const MapInfo& m, uint32_t seed)
{
	if (type == "random") return PickRandom(styles, seed);
	if (type == "adaptive") return PickAdaptive(m);
	return type;
}

} // namespace KT1::Core::AI::Personality
