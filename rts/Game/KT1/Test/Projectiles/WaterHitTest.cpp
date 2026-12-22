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
