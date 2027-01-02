/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/MatchStart/Showcase.h"
#include "Game/KT1/Core/SubDive/DiveState.h"
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"
#include "Game/KT1/Core/UnitMaterial/TextureOrigin.h"
#include "Game/KT1/Test/KT1Test.h"

#include <initializer_list>

KT1_CASE("SHOWCASE-PACK", "Docks and ships fit the southern strip and land units sort in faction sections") {
	using namespace KT1::Core::MatchStart;
	std::vector<Exhibit> exhibits;
	for (int race = 0; race < 4; ++race) {
		for (int i = 0; i < 90; ++i)
			exhibits.push_back({"a" + std::to_string(i), i, i == 40 ? 257 : 128, 128, false, race});   // one as wide as T4-AIR-MEGA-Z
		for (int i = 0; i < 21; ++i)
			exhibits.push_back({"b" + std::to_string(i), i, i < 5 ? 192 : 32, i < 5 ? 256 : 96, true, race});
	}
	Arrange(exhibits, 4096, 4096);
	for (const auto& e : exhibits) {
		if (!e.naval) KT1_CHECK(e.x / 1024 == e.section);
		KT1_CHECK(e.x >= e.width / 2 && e.x <= 4096 - e.width / 2);
		KT1_CHECK(e.naval ? e.z - e.depth / 2 >= 3480 && e.z + e.depth / 2 <= 4040 : e.z + e.depth / 2 <= 4096 - FIELD_END);
		for (const auto& other : exhibits) {
			if (&e == &other) continue;
			if (2 * std::abs(e.x - other.x) < e.width + other.width)
				KT1_CHECK(2 * std::abs(e.z - other.z) >= e.depth + other.depth);
		}
	}
}

KT1_CASE("SHOWCASE-AFLOAT", "Every hull of the gallery ends at the surface, also those that start submerged; sea-bed structures stay down") {
	using namespace KT1::Core::MatchStart;
	namespace SD = KT1::Core::SubDive;
	constexpr float FLOOR = -40.0f, CLEARANCE = 2.0f, FPS = 30.0f;   // Showcase Tundra's channel, 5 map units deep
	struct Hull { const char* name; float depth, seconds; bool starts; };
	// the shipped parity values (supcom_dive_depth, supcom_dive_time, supcom_start_submerged)
	for (const Hull& h : {Hull{"t2_nav_sub_a", 12.0f, 3.9f, true}, Hull{"t2_nav_dest_z", 16.0f, 5.1f, true},
			Hull{"t3_nav_strikesub_a", 16.0f, 5.1f, true}, Hull{"t2_nav_sonar_z", 16.0f, 5.1f, false},
			Hull{"t4_nav_mega_y", 40.0f, 12.8f, false}}) {
		const auto height = [&](float depth) { return SD::TargetHeight(FLOOR, -depth, CLEARANCE, 0.0f); };
		const float start = h.starts ? h.depth : 0.0f;
		// the owner's bug: as placed, a hull that starts submerged is under water
		KT1_CHECK(BerthOf(height(start), FLOOR, false) == (h.starts ? Berth::Sunk : Berth::Afloat));
		KT1_CHECK(GalleryRaises(true, h.starts) == h.starts);
		// after the order it is at the surface when the check runs, and no hull needs longer
		const float end = GalleryRaises(true, h.starts) ? 0.0f : start;
		const float depth = SD::DepthNow(start, end, static_cast<int>(RISE_SECONDS * FPS), h.seconds * FPS);
		KT1_CHECK(BerthOf(height(depth), FLOOR, false) == Berth::Afloat);
		KT1_CHECK(h.seconds < RISE_SECONDS);
	}
	KT1_CHECK(!GalleryRaises(false, false) && !GalleryRaises(false, true));   // surface ships get no order
	KT1_CHECK(BerthOf(FLOOR, FLOOR, false) == Berth::Sunk);                    // a ship on the floor is a failure
	KT1_CHECK(BerthOf(FLOOR, FLOOR, true) == Berth::SeaBed);                   // the sea-bed torpedo launcher belongs there
	KT1_CHECK(BerthOf(0.0f, FLOOR, true) == Berth::Sunk);                      // and not at the surface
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
