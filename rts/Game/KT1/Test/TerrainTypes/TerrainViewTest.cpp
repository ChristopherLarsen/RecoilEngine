/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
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
