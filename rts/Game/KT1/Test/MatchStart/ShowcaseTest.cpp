/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/MatchStart/Showcase.h"
#include "Game/KT1/Core/UnitMaterial/TextureOrigin.h"
#include "Game/KT1/Test/KT1Test.h"

KT1_CASE("SHOWCASE-PACK", "Docks and ships fit the southern strip and land units sort in faction sections") {
	using namespace KT1::Core::MatchStart;
	std::vector<Exhibit> exhibits;
	for (const char faction : std::string("AXYZ")) {
		for (int i = 0; i < 90; ++i)
			exhibits.push_back({"T1-" + std::to_string(i) + faction, i, 128, 128, false});
		for (int i = 0; i < 21; ++i)
			exhibits.push_back({"T2-" + std::to_string(i) + faction, i, i < 5 ? 192 : 32, i < 5 ? 256 : 96, true});
	}
	Arrange(exhibits, 4096, 4096);
	for (const auto& e : exhibits) {
		KT1_CHECK(e.x >= e.width / 2 && e.x <= 4096 - e.width / 2);
		KT1_CHECK(e.naval ? e.z - e.depth / 2 >= 3480 && e.z + e.depth / 2 <= 4040 : e.z < 3400);
		for (const auto& other : exhibits) {
			if (&e == &other) continue;
			if (2 * std::abs(e.x - other.x) < e.width + other.width)
				KT1_CHECK(2 * std::abs(e.z - other.z) >= e.depth + other.depth);
		}
	}
}

KT1_CASE("SHOWCASE-DDS", "Packed unit maps share the export orientation without affecting unrelated textures") {
	using KT1::Core::UnitMaterial::TopDownDDS;
	KT1_CHECK(TopDownDDS("unittextures/t0_land_cmd_a_tex1.dds"));
	KT1_CHECK(TopDownDDS("unittextures/t1_fac_land_a_tex2.dds"));
	KT1_CHECK(TopDownDDS("unittextures/t1_fac_land_a_normal.dds"));
	KT1_CHECK(!TopDownDDS("unittextures/other_tex1.dds") && !TopDownDDS("maps/t1_fac_land_a_tex1.dds"));
}

KT1_CASE("TERRAIN-DDS", "Packed terrain prop atlases keep the palette at the exported UVs") {
	using KT1::Core::UnitMaterial::TopDownDDS;
	KT1_CHECK(TopDownDDS("unittextures/ta_meadow_tex1.dds"));
	KT1_CHECK(TopDownDDS("unittextures/ta_tundra_tex2.dds"));
	KT1_CHECK(!TopDownDDS("unittextures/ta_meadow_normal.dds"));
	KT1_CHECK(!TopDownDDS("maps/ta_meadow_tex1.dds"));
}
