/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move WaterPack: Q-WATERPACK rules (own switch depth, wade depth, water speed factor).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/AdjacentSlope.h"
#include "Game/KT1/Core/Move/WaterPack.h"

#include <cmath>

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

namespace {
// SF-MOV-9 (MOV-009 v10), in map units over the water surface: 2 at x <= 0, falling 1 in 2 to the water line at x = 4, then
// `gradient` a map unit to 6 under it, flat beyond
float Shore(float x, float gradient) {
	if (x <= 0.0f) return 2.0f;
	if (x <= 4.0f) return 2.0f - x / 2.0f;
	return std::fmax(-6.0f, -(x - 4.0f) * gradient);
}
// the first map-unit cell of the shore an amphibious unit with the fixture's land_max_slope of 0.8 cannot enter; -1: none
int FirstSteepCell(float gradient) {
	constexpr float MU = 8.0f;
	const float limit = 1.0f - std::cos(std::atan(0.8f));
	for (int x = -5; x < 30; ++x) {
		const float a = Shore(float(x), gradient) * MU, b = Shore(float(x + 1), gradient) * MU;
		if (TooSteep(AdjacentRise(a, b, a, b), MU, limit)) return x;
	}
	return -1;
}
}

KT1_CASE("MOV-009-L-Q", "a shore of 1 in 2 is crossed, Land until x = 5.2 (depth 0.6) and Seabed from there; one of 1 in 1 stops the unit at its foot, x = 4") {
	KT1_CHECK_EQ(FirstSteepCell(0.5f), -1);
	KT1_CHECK_EQ(FirstSteepCell(1.0f), 4);
	constexpr float MU = 8.0f, SWITCH = 0.6f * MU;           // SF-MOV-9 move.seabed_switch_depth 0.6
	constexpr float STEP = 1.0f / 64;                        // exact in float; 5.2 lies between two steps
	float first = -1;
	int back = 0;
	for (float x = -5; x <= 30; x += STEP) {
		const bool seabed = SeabedAtHeight(Shore(x, 0.5f) * MU, SWITCH);
		if (seabed && first < 0) first = x;
		if (!seabed && first >= 0) ++back;
	}
	KT1_CHECK(first >= 5.2f && first < 5.2f + STEP);
	KT1_CHECK_EQ(back, 0);
}

KT1_CASE("MOV-009-G-H-T", "4.0 on land is 3.6 in water, forwards and backwards, for an effective factor of 0.9; the raw data value acts twice") {
	// MOV-009 v10 R7 counts the effective factor, applied once. The engine is given the original's raw multiplier and applies it
	// twice, as the original does (recheck 03-062): the raw value of an effective 0.9 is its root
	const float raw = std::sqrt(0.9f);
	KT1_CHECK(std::fabs(4.0f * WaterSpeedFactor(true, false, raw) - 3.6f) < 1e-5f);
	KT1_CHECK_EQ(4.0f * WaterSpeedFactor(false, false, raw), 4.0f);
	// PARITY: URL0203 Physics.WaterSpeedMultiplier 0.9: 0.81 of its land speed
	KT1_CHECK(std::fabs(4.0f * WaterSpeedFactor(true, false, 0.9f) - 3.24f) < 1e-5f);
}
