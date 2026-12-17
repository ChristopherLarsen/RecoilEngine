/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/NodeTerrain.h"
#include <bit>

KT1_CASE("PATHPROBE-TERRAIN","terrain reuse requires the exact node in the same search") {
	using KT1::Core::Move::NodeTerrain;
	for (unsigned search = 0; search < 8; ++search) {
		NodeTerrain table;
		unsigned calls = 0;
		auto check = [&](unsigned x, unsigned z, bool miss) {
			const unsigned key = x + 4096 * z;
			const float speed = key % 17 == 0 ? -0.0f : float(key + search) / 13.0f;
			const bool inside = (key + search) % 7 != 0;
			const unsigned before = calls;
			const auto value = table.Lookup(key, x, z, [&] {
				++calls;
				return NodeTerrain::Sample{speed, inside};
			});
			KT1_CHECK(calls == before + unsigned(miss));
			KT1_CHECK(std::bit_cast<unsigned>(speed) == std::bit_cast<unsigned>(value.speed));
			KT1_CHECK(value.inside == inside);
		};
		for (unsigned z = 0; z < 32; ++z) {
			for (unsigned x = 0; x < 512; x += 2) {
				// Two nodes with the same slot. The next row starts with
				// different keys even when the hash is unchanged.
				check(x, z, true);
				check(x, z, false);
				check(x + 512, z, true);
				check(x, z, true);
			}
		}
	}
}
