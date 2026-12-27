/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/Placement/TerrainHeights.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>
#include <initializer_list>

namespace {
using KT1::Core::Placement::Foundation;

KT1_CASE("TERRAIN-FACTORY-RIM", "Bug 34: bound twist under the base without changing the centre grade or outer edges") {
	const Foundation site{0, 0, 9, 9};
	for (float saddle : {-2.0f, -0.25f, 0.0f, 0.25f, 2.0f}) {
		float h[10][10] = {};
		const auto plane = [](int x, int z) { return 100.0f + x - z * 0.5f; };
		for (int z : {0, 9}) for (int x : {0, 9})
			h[z][x] = plane(x, z) + (x == z ? saddle : -saddle);
		const auto read = [&](int x, int z) { return h[z][x]; };
		const auto write = [&](int x, int z, float value) { h[z][x] = value; };
		KT1_CHECK(site.Level(false, read, write));
		const float before = h[2][2];
		const bool needsFit = std::fabs(saddle) > 1.0f;
		KT1_CHECK(site.Level(false, read, write, 5, 5) == needsFit);
		KT1_CHECK(!site.Level(false, read, write, 5, 5));
		for (int z : {2, 7}) for (int x : {2, 7})
			KT1_CHECK(std::fabs(h[z][x] - plane(x, z)) <= 0.401f);
		KT1_CHECK(std::fabs(h[4][4] + h[4][5] - plane(4, 4) - plane(5, 4)) < 0.001f);
		KT1_CHECK(site.Level(false, read, write) == needsFit);
		KT1_CHECK(h[2][2] == before);
		KT1_CHECK(!site.Level(false, read, write, 9, 9));
		KT1_CHECK(site.Level(true, read, write, 5, 5));
		KT1_CHECK(h[2][2] == 102.25f && h[0][0] == 102.25f);
	}
}

} // namespace
