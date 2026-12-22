/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// naval-floor (owner 2026-12-19: "Boats should be floating on the water, not at the bottom of the sea"): the height a hull has
// after each way into the water, by the same Core rules the engine's steps use: RideHeight (creation, each frame, landing),
// TargetHeight and DepthNow (submarines), CargoDrop (the fall from a transport).

#include "../KT1Test.h"

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Move/LayerTransition.h"
#include "Game/KT1/Core/Move/RideHeight.h"
#include "Game/KT1/Core/Move/WaterPack.h"
#include "Game/KT1/Core/SubDive/DiveState.h"
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"

#include <cmath>

using namespace KT1::Core;

namespace {
	// the four ways in, by the height a unit is handed over at, above or below the surface
	struct Way { const char* name; float (*start)(float floor); };
	constexpr Way WAYS[] = {
		{"spawn", [](float floor) { return floor; }},          // the match start and the gallery give the ground's height
		{"raised from a wreck", [](float floor) { return floor; }}, // the wreck lies on the sea floor
		{"transport drop", [](float) { return 48.0f; }},       // let go in the air
		{"factory exit", [](float) { return 0.0f; }},          // the dock's pad is at the surface
	};
	// falls until it lands, as UpdateControlledDrop does with the ride height as its ground
	float Fall(float y, float ground) {
		float vy = 0.0f;
		for (int f = 0; f < 600; f++) {
			vy -= 0.1f;
			const auto step = Carry::CargoDrop(y, vy, ground);
			y += step.dy;
			if (step.landed) break;
		}
		return y;
	}
	constexpr float SHALLOW[] = {-12.0f, -13.0f, -16.0f, -24.0f}; // from the draft of a ship class, 1.5 map units, down
}

KT1_CASE("NAVAL-FLOOR-SHIP", "a surface ship floats at height 0 after every way into shallow water, on the water layer") {
	for (const float floor : SHALLOW) {
		for (const Way& way : WAYS) {
			float y = way.start(floor);
			if (y > 0.0f) y = Fall(y, Move::RideHeight(floor, 0.0f));
			y = Move::RideHeight(floor, 0.0f);                  // the first frame's step looks at the ground alone
			KT1_CHECK_EQ(y, 0.0f);
		}
		KT1_CHECK_EQ(Fall(48.0f, Move::RideHeight(floor, 0.0f)), 0.0f); // and a falling hull never goes under on its way
		KT1_CHECK(Move::LayerTransition::UsesShipSnap(true, false, 0.0f, floor, 0.0f));
	}
	// ashore it stands on the ground; a hull with a waterline sits that much lower, never in the ground
	KT1_CHECK_EQ(Move::RideHeight(5.0f, 0.0f), 5.0f);
	KT1_CHECK_EQ(Move::RideHeight(-40.0f, 3.0f), -3.0f);
	KT1_CHECK_EQ(Move::RideHeight(-2.0f, 3.0f), -2.0f);
	KT1_CHECK_EQ(Move::RideHeight(0.0f, 0.0f), 0.0f);
}

KT1_CASE("NAVAL-FLOOR-SUB", "a submarine in shallow water keeps clear of the floor whatever height it came in at, and comes up to 0") {
	constexpr float DIVE = 12.0f, CLEAR = 2.4f, FRAMES = 3.9f * 30.0f; // t1_nav_sub_x: 1.5 and 0.3 map units
	for (const float floor : SHALLOW) {
		// it starts submerged (MOV-011 v5): at full depth from its first step, lifted where the floor is near
		const float down = SubDive::TargetHeight(floor, -SubDive::DepthNow(DIVE, DIVE, 0, FRAMES), CLEAR, 0.0f);
		KT1_CHECK(down >= floor + CLEAR - 0.001f && down < 0.0f);
		KT1_CHECK(std::fabs(down - std::fmax(-DIVE, floor + CLEAR)) < 0.001f);
		// after the surface order of a dock or the gallery
		KT1_CHECK_EQ(SubDive::TargetHeight(floor, -SubDive::DepthNow(DIVE, 0.0f, 200, FRAMES), CLEAR, 0.0f), 0.0f);
	}
}

KT1_CASE("NAVAL-FLOOR-WALKER", "what does not float belongs on the floor: an amphibious tank dropped into shallow water") {
	for (const float floor : SHALLOW) {
		KT1_CHECK(std::fabs(Fall(48.0f, floor) - floor) < 0.001f);
		KT1_CHECK(Move::SeabedAtHeight(floor, 0.0f));
	}
}
