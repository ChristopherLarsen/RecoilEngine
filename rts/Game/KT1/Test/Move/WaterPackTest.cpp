/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move WaterPack: Q-WATERPACK rules (own switch depth, wade depth, water speed factor).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/WaterPack.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-WATERPACK-SWITCH", "an amphibious unit goes to the seabed at its own depth and back to land below it") {
	const float sw = 0.3f;
	bool on = false;
	on = NextOnSeabed(on, 0.2f, sw);
	KT1_CHECK(!on);                       // shallower than its depth: still Land
	on = NextOnSeabed(on, 0.3f, sw);
	KT1_CHECK(on);                        // at its depth: Seabed
	on = NextOnSeabed(on, 0.1f, sw);
	KT1_CHECK(!on);                       // back above its depth: Land again (one threshold, no latch)
	on = NextOnSeabed(on, 0.0f, sw);
	KT1_CHECK(!on);                       // ashore: Land
	bool deep = NextOnSeabed(false, 0.5f, 0.95f);
	KT1_CHECK(!deep);                     // a unit with a deeper switch depth is still Land at 0.5
	KT1_CHECK(NextOnSeabed(false, 0.95f, 0.95f));
	KT1_CHECK(NextOnSeabed(false, 0.01f, 0.0f));   // no own depth: the water line
	KT1_CHECK(!NextOnSeabed(true, 0.0f, 0.0f));
}

KT1_CASE("MOVE-WATERPACK-CURRENT", "a fresh spawn and an idle relocation use the current terrain for both layer and speed") {
	const float sw = 2.4f;   // t2_land_amph_x, elmos
	KT1_CHECK(SeabedAtHeight(-3.0f, sw));
	KT1_CHECK_EQ(WaterSpeedFactor(SeabedAtHeight(-sw, sw), false, 0.9f), 0.9f * 0.9f);
	KT1_CHECK_EQ(WaterSpeedFactor(SeabedAtHeight(-2.0f, sw), false, 0.9f), 1.0f);
	KT1_CHECK(!SeabedAtHeight(0, 0) && SeabedAtHeight(-0.1f, 0));
}

KT1_CASE("MOVE-WATERPACK-SHORE", "a land-only unit with wade depth 0 stops at the shoreline; a wade depth lets it in that far") {
	KT1_CHECK(!WaterBlocksLand(0.0f, 0.0f));      // dry ground
	KT1_CHECK(WaterBlocksLand(0.01f, 0.0f));      // the first water blocks it
	KT1_CHECK(WaterBlocksLand(3.0f, 0.0f));
	KT1_CHECK(!WaterBlocksLand(5.0f, 10.0f));     // the shared land class (10) still wades
	KT1_CHECK(WaterBlocksLand(11.0f, 10.0f));
}

KT1_CASE("MOVE-WATERPACK-WALK", "03-120 a walking destroyer halves speed only ashore") {
	KT1_CHECK_EQ(40.0f * WaterSpeedFactor(false, false, 1.0f, 0.5f), 20.0f);
	KT1_CHECK_EQ(40.0f * WaterSpeedFactor(true, false, 1.0f, 0.5f), 40.0f);
	KT1_CHECK_EQ(40.0f * WaterSpeedFactor(true, true, 1.0f, 0.5f), 40.0f);
}

KT1_CASE("MOVE-WADE-SHARE", "a walking ship over a bed less deep than three times its offset: depth / (3 x offset), at least half (CAiPathSpline.cpp:1365-1377)") {
	constexpr float offset = -8.0f;                          // URS0201: one map unit
	KT1_CHECK_EQ(WadeShare(5.0f, offset), 1.0f);             // on dry land
	KT1_CHECK_EQ(WadeShare(-6.0f, offset), 0.5f);
	KT1_CHECK_EQ(WadeShare(-18.0f, offset), 0.75f);
	KT1_CHECK_EQ(WadeShare(-24.0f, offset), 1.0f);
	KT1_CHECK_EQ(WadeShare(-6.0f, -0.8f), 1.0f);             // a hover tank's default offset
}

KT1_CASE("MOVE-WATERPACK-HOVER", "a hover unit's water speed is its factor (squared below 1) times its land speed; ships and subs and land keep theirs") {
	const float land = 4.0f;
	KT1_CHECK_EQ(land * WaterSpeedFactor(true, false, 0.9f), land * 0.9f * 0.9f);
	KT1_CHECK_EQ(land * WaterSpeedFactor(false, false, 0.9f), land);
	KT1_CHECK_EQ(land * WaterSpeedFactor(true, true, 0.5f), land);
	KT1_CHECK_EQ(land * WaterSpeedFactor(true, false, 1.0f), land);
	KT1_CHECK_EQ(WaterSpeedFactor(true, false, 0.0f), 0.01f);
}
