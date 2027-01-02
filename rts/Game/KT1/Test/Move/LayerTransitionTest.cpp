/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move LayerTransition: the timed land/water transition (03-070, 03-075).

#include <cmath>

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/LayerTransition.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-STRUCTURE-LAYER", "02-035/040: static submerged, floating and seabed occupancy") {
	using LayerTransition::StructureLayer;
	KT1_CHECK(std::string_view(StructureLayer(0, true, "land,water surface")) == "land");
	KT1_CHECK(std::string_view(StructureLayer(-1, true, "land,water surface")) == "water");
	KT1_CHECK(std::string_view(StructureLayer(-16, false, "land,sea floor")) == "seabed");
	KT1_CHECK(std::string_view(StructureLayer(-16, false, "under water")) == "sub");
	KT1_CHECK(std::string_view(StructureLayer(-16, false, "land,sub")) == "sub");
	KT1_CHECK(std::string_view(StructureLayer(-1, false, "")) == "seabed");
}

KT1_CASE("MOVE-STAY-WATER", "03-120 a water-only footprint cannot be activated on land or in insufficient depth") {
	using LayerTransition::CanLockToWater;
	KT1_CHECK(!CanLockToWater(4, -8, 12));
	KT1_CHECK(!CanLockToWater(-8, -8, 0));
	KT1_CHECK(!CanLockToWater(-10, -8, 12));
	KT1_CHECK(CanLockToWater(-12, -8, 12));
}

KT1_CASE("MOVE-HOVER-SHORE", "DS-000127 a hover unit changes to water at the original's depth, not at the surface") {
	using namespace LayerTransition;
	const float plain = ChangeOffset(true, false, 0.0f, 0.0f);
	KT1_CHECK(!Wet(0.5f, plain) && !Wet(-0.5f, plain));       // shallows: still land
	KT1_CHECK(Wet(-1.0f, plain));
	KT1_CHECK_EQ(ChangeOffset(true, false, 0.0f, 4.8f), -4.8f);    // the def's switch depth
	KT1_CHECK_EQ(ChangeOffset(true, true, -8.0f, 4.8f), -8.0f);    // its own offset wins
	KT1_CHECK_EQ(ChangeOffset(true, true, 0.0f, 0.0f), 0.0f);
	KT1_CHECK_EQ(ChangeOffset(false, false, 0.0f, 4.8f), 0.0f);    // seabed walkers use their switch depth elsewhere
}

KT1_CASE("MOVE-AMPHIB-SHORE", "03-070/075 a floating hull crosses the configured shoreline in both directions") {
	using namespace LayerTransition;
	// The parity floating destroyer changes at one map unit of depth over four seconds.
	constexpr float offset = -8.0f;
	KT1_CHECK_EQ(FloatingHeight(4.0f, offset, 0.0f), 4.0f);
	KT1_CHECK_EQ(FloatingHeight(-3.0f, offset, 0.0f), -3.0f);
	KT1_CHECK(!Wet(-8.0f, offset) && Wet(-8.5f, offset));
	const float walk = FloatingHeight(-8.0f, offset, 0.0f);
	const float sail = FloatingHeight(-8.5f, offset, 0.0f);
	KT1_CHECK_EQ(Blend(walk, sail, Share(30, 120)), -6.0f);
	KT1_CHECK_EQ(Blend(sail, walk, Share(30, 120)), -2.0f);
	KT1_CHECK_EQ(FloatingHeight(-3.0f, 0.0f, 0.0f), 0.0f);
}

KT1_CASE("MOVE-LAYERTRANS", "flip point shifted by the offset; share runs 0..1 over the frames; no frames = done at once") {
	KT1_CHECK(LayerTransition::Wet(-0.5f, 0.0f));
	KT1_CHECK(!LayerTransition::Wet(-0.5f, -1.0f));
	KT1_CHECK(LayerTransition::Wet(-1.5f, -1.0f));
	KT1_CHECK_EQ(LayerTransition::Share(0, 40), 0.0f);
	KT1_CHECK_EQ(LayerTransition::Share(10, 40), 0.25f);
	KT1_CHECK_EQ(LayerTransition::Share(40, 40), 1.0f);
	KT1_CHECK_EQ(LayerTransition::Share(5, 0), 1.0f);
	KT1_CHECK_EQ(LayerTransition::Blend(2.0f, -2.0f, 0.25f), 1.0f);
}

KT1_CASE("MOVE-LAYERTRANS-HOVER", "a hover unit shows its own height and lean while its layer changes; held still, or no hover unit, it shows the blend") {
	KT1_CHECK(!LayerTransition::ShowsBlend(true, false));
	KT1_CHECK(LayerTransition::ShowsBlend(true, true));
	KT1_CHECK(LayerTransition::ShowsBlend(false, false) && LayerTransition::ShowsBlend(false, true));
}

KT1_CASE("MOVE-DS63-FLOAT-AMPH-LAND-CORNERS", "DS-000063 a hover-height-0 floater on land takes the corner snap, not the ship path") {
	using LayerTransition::UsesShipSnap;
	KT1_CHECK(!UsesShipSnap(true, true, 0.0f, 10.0f, 0.0f)); // amphibious floater on land: corners
	KT1_CHECK(UsesShipSnap(true, true, 0.0f, -10.0f, 0.0f)); // over water: ship ride
	KT1_CHECK(!UsesShipSnap(true, true, 0.0f, -2.0f, -4.0f)); // shallows above the flip point: corners
	KT1_CHECK(!UsesShipSnap(true, true, 5.0f, -10.0f, 0.0f)); // true hover: never
	KT1_CHECK(UsesShipSnap(true, false, 0.0f, 10.0f, 0.0f)); // ship class unchanged
	KT1_CHECK(!UsesShipSnap(false, true, 0.0f, -10.0f, 0.0f)); // not a floater
}

KT1_CASE("MOVE-DRY-SHIP", "a ship on dry ground loses one percent of its full health a tenth of a second at every step rate") {
	for (const int stepsPerTick : {1, 2, 3}) {
		float lost = 0.0f;
		for (int i = 0; i < 10 * stepsPerTick; ++i) lost += KT1::Core::Move::LayerTransition::DryShipDamage(1000.0f, stepsPerTick);   // one second
		KT1_CHECK(std::fabs(lost - 100.0f) < 0.01f);
	}
}
