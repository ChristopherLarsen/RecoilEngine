/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: PlantFallState.h, as map_plants.lua has it: in float, in its order.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/PlantFall/PlantFallState.h"

#include <cmath>
#include <utility>

namespace KT1::Core::PlantFall {

namespace {
float Mod(float a, float b) { return a - std::floor(a / b) * b; }   // DESIGN: Lua's %
constexpr float TOUCH = 1e-3f;         // DESIGN (map_plants.lua): touching at the very centre, elmos
}

const Def* State::DefOf(int32_t def) const {
	const auto it = defs.find(def);
	return it != defs.end() ? &it->second : nullptr;
}
void State::SetSingles(const std::string& biome, std::vector<int32_t> list) {
	for (Biome& b : singlesOf) {
		if (b.name != biome) continue;
		b.defs = std::move(list);
		return;
	}
	singlesOf.push_back({biome, std::move(list)});
}

const std::vector<int32_t>& State::Singles(const std::string& biome) const {
	for (const Biome& b : singlesOf) if (b.name == biome) return b.defs;
	return anySingles;
}

float Draw(int32_t feature, float salt, float low, float high) {
	// DESIGN (map_plants.lua): a multiplicative hash of the id
	const float h = Mod(static_cast<float>(feature) * 2654435761.0f + salt * 40503.0f, 4294967296.0f);
	return low + (high - low) * (Mod(h, 10007.0f) / 10006.0f);   // DESIGN (map_plants.lua): the hash's prime
}

float FellDraw(uint32_t n) {
	uint32_t h = n * 0x9E3779B9u + 0x7F4A7C15u;   // DESIGN: a 32-bit integer mix (lowbias32); any random source (MAP-002-M)
	h ^= h >> 16;
	h *= 0x7FEB352Du;
	h ^= h >> 15;
	h *= 0x846CA68Bu;
	h ^= h >> 16;
	return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);   // DESIGN: 24 bits, exact in float
}

void Direction(float fx, float fz, float x, float z, int32_t feature, float& ux, float& uz) {
	const float dx = fx - x, dz = fz - z;
	const float d = std::sqrt(dx * dx + dz * dz);
	if (d > TOUCH) {
		ux = dx / d;
		uz = dz / d;
		return;
	}
	ux = feature % 2 == 0 ? 1.0f : -1.0f;   // DESIGN: along x, by the id's parity
	uz = 0;
}

} // namespace KT1::Core::PlantFall
