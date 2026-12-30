/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which pieces may stand still in the picture, and when (Core/DrawHost/PosePause.h)

#include "../KT1Test.h"

#include <cmath>
#include <initializer_list>

#include "Game/KT1/Core/DrawHost/PosePause.h"

namespace PP = KT1::Core::DrawHost::PosePause;

KT1_CASE("DRAWHOST-POSE-NAMES", "only pieces that show movement may stand still, no turret, gun, arm or door") {
	for (const char* n: {"leg1", "leg2_x", "knee4", "foot_left", "l_front_shin", "r_rear_hip", "wheel12", "track2", "rotor3", "prop",
		"starboard_propeller", "wing_l", "port_hindwing", "flaperon1_r", "spin1", "lamp2", "jet1", "sole3", "hock1"})
		KT1_CHECK(PP::PictureOnly(n));
	// what the match uses, or what tells the player what a unit does
	for (const char* n: {"base", "turret1", "turret_pitch_1", "barrel1", "muzzle1_2", "gun1_1", "arm_yaw", "arm_fore_l", "nano", "nano1",
		"door1", "bay_door_l", "lid1", "gear1", "gear_nose", "dep1", "act1", "upg1", "landing", "wrist", "lift", "pad1", "radar", "torso_aim",
		"wake", "front_right_wake", "socket_wingtip_l", "socket_exhaust_l", "socket_arm_left", "legacy", "winglet", ""})
		KT1_CHECK(!PP::PictureOnly(n));
}

KT1_CASE("DRAWHOST-POSE-SIZE", "a unit's size on screen falls with distance and grows with its size") {
	// a ball as far away that the view is 100 high there: it is tall by its share of the view
	KT1_CHECK(std::abs(PP::PixelsTall(5.0f, 50.0f, 1000.0f, 1.0f) - 100.0f) < 0.01f);
	KT1_CHECK(std::abs(PP::PixelsTall(5.0f, 100.0f, 1000.0f, 1.0f) - 50.0f) < 0.01f);   // half at twice the distance
	KT1_CHECK(std::abs(PP::PixelsTall(20.0f, 100.0f, 1000.0f, 1.0f) - 200.0f) < 0.01f);   // a giant stays large four times longer
	KT1_CHECK(PP::PixelsTall(5.0f, 0.0f, 1000.0f, 1.0f) >= 1000.0f);   // the camera inside it
	KT1_CHECK(PP::PixelsTall(0.0f, 0.0f, 1000.0f, 1.0f) >= 1000.0f);   // no size known: never still
}

KT1_CASE("DRAWHOST-POSE-LIMIT", "a unit stands still below the limit and moves again a little above it") {
	KT1_CHECK(!PP::Still(1.0f, 0.0f, false));   // no limit: never
	KT1_CHECK(!PP::Still(1.0f, 0.0f, true));
	KT1_CHECK(PP::Still(19.0f, 20.0f, false));
	KT1_CHECK(!PP::Still(20.0f, 20.0f, false));
	KT1_CHECK(PP::Still(21.0f, 20.0f, true));    // still already: stays so close to the limit
	KT1_CHECK(!PP::Still(24.0f, 20.0f, true));
}
