/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// KT1 Rally core, engine-free (DS-000102, FAC-002 v10 R14): whether structures close in the factory a unit leaves. A single
// wall on the exit path is gone round; only a unit with no way out stops inside the walls.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace KT1::Core::Rally {

// a structure's footprint, elmos: centre and half sides
struct Slab { float x = 0, z = 0, halfX = 0, halfZ = 0; };

constexpr float WALLED_STEP = 4.0f;   // DESIGN: elmos between tried centres (half a footprint square: every centre a unit can stand on)

// true: a unit of half side `mine`, starting at (x, z), cannot get `out` elmos away from there on either axis past the slabs
// (the factory itself is not one of them)
inline bool WalledIn(float x, float z, float mine, float out, const std::vector<Slab>& slabs) {
	const float ox = std::floor(x / WALLED_STEP) * WALLED_STEP, oz = std::floor(z / WALLED_STEP) * WALLED_STEP;
	const int32_t half = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(out / WALLED_STEP)));
	const int32_t side = 2 * half + 1;
	std::vector<uint8_t> shut(static_cast<size_t>(side) * side, 0);
	for (const Slab& s : slabs) {
		// centres strictly nearer than the two half sides overlap; touching is free
		const auto lo = [&](float c, float r, float o) { return std::max<int32_t>(0, half + static_cast<int32_t>(std::floor((c - r - o) / WALLED_STEP)) + 1); };
		const auto hi = [&](float c, float r, float o) { return std::min<int32_t>(side - 1, half + static_cast<int32_t>(std::ceil((c + r - o) / WALLED_STEP)) - 1); };
		const int32_t x1 = hi(s.x, s.halfX + mine, ox), z1 = hi(s.z, s.halfZ + mine, oz);
		for (int32_t j = lo(s.z, s.halfZ + mine, oz); j <= z1; ++j)
			for (int32_t i = lo(s.x, s.halfX + mine, ox); i <= x1; ++i) shut[static_cast<size_t>(j) * side + i] = 1;
	}
	std::vector<int32_t> open{half * side + half};
	shut[open.front()] = 1;
	while (!open.empty()) {
		const int32_t at = open.back(), i = at % side, j = at / side;
		open.pop_back();
		if (i == 0 || j == 0 || i == side - 1 || j == side - 1) return false;
		for (const int32_t to : {at - 1, at + 1, at - side, at + side}) {
			if (shut[to] != 0) continue;
			shut[to] = 1;
			open.push_back(to);
		}
	}
	return true;
}

} // namespace KT1::Core::Rally
