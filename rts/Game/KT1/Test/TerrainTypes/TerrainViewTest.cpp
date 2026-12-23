/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <cmath>

#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Core/TerrainTypes/TerrainView.h"

using namespace KT1::Core::TerrainView;

KT1_CASE("TERRAIN-CLUTTER", "20-001: eye radius, map edges and visible building clearance") {
	const auto edge = Cells(100, 8, 100, 48);
	KT1_CHECK(edge.first == 1 && edge.last == 2);
	const auto outside = Cells(-120, 20, 100, 48);
	KT1_CHECK(outside.last < outside.first);
	KT1_CHECK(InRadius(3, 4, 0, 5) && !InRadius(3, 4, 1, 5));
	const Site site{24, 36, 12, 6};
	KT1_CHECK(site.Covers(37, 36, 2) && !site.Covers(24, 45, 2));
}

KT1_CASE("TERRAIN-WALL", "20-055: an explicit whole-map rectangle has no wall") {
	KT1_CHECK(!Inset(0, 0, 0, 0, 128, 256));
	KT1_CHECK(!Inset(0, 0, 128, 256, 128, 256));
	KT1_CHECK(Inset(0, 0, 128, 224, 128, 256));
	KT1_CHECK(Inset(1, 0, 128, 256, 128, 256));
}

KT1_CASE("TERRAIN-RING", "the dark ring: four bands that tile the area between the playable rectangle and the map") {
	Band b[4];
	KT1_CHECK(RingBands(0, 0, 128, 256, 128, 256, b) == 0);        // whole map: no ring
	KT1_CHECK(RingBands(32, 64, 96, 192, 128, 256, b) == 4);
	float area = 0;
	for (const Band& r : b) area += (r.x1 - r.x0) * (r.z1 - r.z0);
	KT1_CHECK(area == 128.0f * 256.0f - 64.0f * 128.0f);           // exact tiling, no overlap
	KT1_CHECK(RingBands(0, 0, 96, 256, 128, 256, b) == 1);         // only the right edge is inset
	KT1_CHECK(b[0].x0 == 96 && b[0].x1 == 128 && b[0].z0 == 0 && b[0].z1 == 256);
}

KT1_CASE("TERRAIN-GHOST-RAY", "the ground hides a unit by the same rule with and without the height limit, on fewer look-ups") {
	const auto ground = [](float x, float z) { return 40.0f * std::sin(x * 0.013f) * std::cos(z * 0.017f); };
	int plain = 0, limited = 0, hidden = 0, same = 0, rays = 0;
	for (int eye = 0; eye < 60; ++eye) {
		for (int unit = 0; unit < 60; ++unit) {
			const float from[3] = {eye * 31.0f, 20.0f + eye * 6.0f, 900.0f};
			const float tx = unit * 29.0f, tz = unit * 7.0f;
			const float to[3] = {tx, ground(tx, tz) + 3.0f, tz};
			const bool a = GroundHides(from, to, 24, 4.0f, 1e30f, [&](float x, float z) { ++plain; return ground(x, z); });
			const bool b = GroundHides(from, to, 24, 4.0f, 41.0f, [&](float x, float z) { ++limited; return ground(x, z); });
			++rays;
			same += a == b;
			hidden += a;
		}
	}
	KT1_CHECK_EQ(same, rays);
	KT1_CHECK(hidden > 0 && hidden < rays);
	KT1_CHECK(limited * 2 < plain);
}

KT1_CASE("TERRAIN-WEATHER", "map cloud emitters stay above the water plane and follow land elevation") {
	KT1_CHECK_EQ(WeatherBase(-120.0f, 300.0f), 300.0f);
	KT1_CHECK_EQ(WeatherBase(50.0f, 300.0f), 350.0f);
	KT1_CHECK_EQ(WeatherBase(-120.0f, 0.0f), 0.0f);
}

KT1_CASE("TERRAIN-DISTANCE-FOG", "20-024: biome curves alone cannot enable distance fog") {
	KT1_CHECK(!FogEnabled(true, false, 300, 1));
	KT1_CHECK(!FogEnabled(false, true, 300, 1));
	KT1_CHECK(!FogEnabled(true, true, 0, 1));
	KT1_CHECK(FogEnabled(true, true, 300, 1));
}
