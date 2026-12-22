/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: the water hit of an effect layer (NEXT row projfx-water-generic).

#include "Game/KT1/Core/Projectiles/WaterHit.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Projectiles;

KT1_CASE("WATER-HIT-OPEN", "a shot that ends on open water shows the splash; one that strikes a ship at the waterline shows the land set") {
	const WaterHit open = WaterHitOf(true, false, false);
	KT1_CHECK(open.open && !open.struck && !open.underOpen && !open.underStruck);
	const WaterHit ship = WaterHitOf(true, false, true);
	KT1_CHECK(!ship.open && ship.struck && !ship.underOpen && !ship.underStruck);
}

KT1_CASE("WATER-HIT-UNDER", "under water the two are told apart the same way, and no surface layer shows") {
	const WaterHit miss = WaterHitOf(false, true, false);
	KT1_CHECK(!miss.open && !miss.struck && miss.underOpen && !miss.underStruck);
	const WaterHit sub = WaterHitOf(false, true, true);
	KT1_CHECK(!sub.open && !sub.struck && !sub.underOpen && sub.underStruck);
}

KT1_CASE("WATER-HIT-LAND", "on land and in the air no water layer shows, struck or not") {
	for (const bool struck : {false, true}) {
		const WaterHit land = WaterHitOf(false, false, struck);
		KT1_CHECK(!land.open && !land.struck && !land.underOpen && !land.underStruck);
	}
}

KT1_CASE("WATER-LAYER-SURFACE", "a layer that starts at the surface is lifted out of the deep, and never pulled down to it") {
	const float deep = HitDepth(true, -40.0f, 0.0f);
	KT1_CHECK_EQ(deep, 40.0f);
	KT1_CHECK_EQ(LayerHeight(true, deep, -40.0f), 0.0f);
	KT1_CHECK_EQ(LayerHeight(false, deep, -40.0f), -40.0f);                       // without the key: at the hit, as before
	KT1_CHECK_EQ(LayerHeight(true, HitDepth(true, 3.0f, 0.0f), 3.0f), 3.0f);      // a hull struck over the waterline
	KT1_CHECK_EQ(LayerHeight(true, HitDepth(false, -4.0f, 0.0f), -4.0f), -4.0f);  // no water there
	KT1_CHECK_EQ(LayerHeight(true, HitDepth(true, -40.0f, -16.0f), -40.0f), -16.0f);
}

KT1_CASE("WATER-LAYER-DEPTH", "a layer with a greatest depth is left out by a deeper hit only; without one it is always made") {
	KT1_CHECK(ShownAtDepth(0.0f, 20.0f) && ShownAtDepth(20.0f, 20.0f));
	KT1_CHECK(!ShownAtDepth(20.5f, 20.0f));
	for (const float depth : {0.0f, 20.0f, 5000.0f})
		KT1_CHECK(ShownAtDepth(depth, 0.0f) && ShownAtDepth(depth, -1.0f));
}

KT1_CASE("GROUND-LAYER-PLACE", "a layer on the ground starts there however high the effect is; without the key it stays at the effect") {
	KT1_CHECK_EQ(GroundLayerHeight(true, 12.0f, 52.0f), 12.0f);
	KT1_CHECK_EQ(GroundLayerHeight(true, 12.0f, 9.0f), 12.0f);                    // a muzzle sunk into a slope
	KT1_CHECK_EQ(GroundLayerHeight(false, 12.0f, 52.0f), 52.0f);
	KT1_CHECK_EQ(GroundLayerHeight(false, -40.0f, LayerHeight(true, HitDepth(true, -30.0f, 0.0f), -30.0f)), 0.0f);   // atSurface as before
}

KT1_CASE("GROUND-LAYER-SHOWN", "none over water, none higher than its greatest height; without the keys it is always made") {
	KT1_CHECK(ShownOverGround(true, 60.0f, 60.0f, 0.0f, 0.0f) && ShownOverGround(true, 60.0f, 72.0f, 12.0f, 0.0f));
	KT1_CHECK(!ShownOverGround(true, 60.0f, 60.5f, 0.0f, 0.0f));
	KT1_CHECK(!ShownOverGround(true, 60.0f, 10.0f, -3.0f, 0.0f));                 // a ship's gun
	KT1_CHECK(!ShownOverGround(true, 0.0f, 10.0f, 5.0f, 8.0f));                   // the water stands higher here
	KT1_CHECK(ShownOverGround(true, 0.0f, 5000.0f, 0.0f, 0.0f));
	KT1_CHECK(!ShownOverGround(false, 60.0f, 100.0f, 0.0f, 0.0f));                // the height alone, in the air
	for (const float ground : {-500.0f, 0.0f, 300.0f})
		KT1_CHECK(ShownOverGround(false, 0.0f, 900.0f, ground, 0.0f) && ShownOverGround(false, -1.0f, -90.0f, ground, 0.0f));
}
