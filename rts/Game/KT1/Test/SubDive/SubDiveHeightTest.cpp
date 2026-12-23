/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/SubDiveHeight.h, engine-free: a fully dived seabed-following submarine rides the floor contour at
// most half a map unit below its normal dive; any other submarine holds its dive depth, lifted only in shallows (03-119).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/SubDive/SubDiveHeight.h"

using namespace KT1::Core::SubDive;

KT1_CASE("SUBDIVE-FOLLOW-DEEP", "a follower tracks a nearby floor but cannot plunge into a trench") {
	KT1_CHECK_EQ(TargetHeight(-52.0f, -40.0f, 10.0f, 4.0f), -42.0f);
	KT1_CHECK_EQ(TargetHeight(-200.0f, -40.0f, 10.0f, 4.0f), -44.0f);
}

KT1_CASE("SUBDIVE-FOLLOW-CLAMP", "following in shallows sits floor + clearance, never above the surface") {
	KT1_CHECK(std::fabs(TargetHeight(-1.0f, -5.2f, 0.26f, 4.0f) - (-0.74f)) < 1e-6f);
	KT1_CHECK_EQ(TargetHeight(1.0f, -5.2f, 0.26f, 4.0f), 0.0f);
}

KT1_CASE("SUBDIVE-HULL", "PARITY:MO6 a giant's hull follows the sea floor while it is down: 1.2 map units above it, at most 0.5 below the unit, back to the unit when it rises") {
	constexpr float CLEAR = 9.6f, DROP = 4.0f, UNIT = -40.0f;   // elmos
	const auto shift = [](float floorY, bool down = true) { return HullShift(down, floorY, UNIT, CLEAR, DROP); };
	KT1_CHECK_EQ(shift(-200.0f), -4.0f);                         // deep: the whole half map unit
	KT1_CHECK(std::fabs(shift(-52.0f) - (-2.4f)) < 1e-4f);       // the floor near: 9.6 above it
	KT1_CHECK(std::fabs(shift(-42.0f) - 7.6f) < 1e-4f);          // nearer than that: the hull stands above the unit
	KT1_CHECK_EQ(shift(-42.0f, false), 0.0f);                    // rising, diving or up: the unit's own height
	KT1_CHECK_EQ(TargetHeight(-200.0f, UNIT, 2.0f, 0.0f), UNIT); // and the unit stays at its depth
}

KT1_CASE("SUBDIVE-HULL-ONCE", "PARITY:MO6 the hull follows the floor on the first dive only (UES0401_script.lua:86,109, UAS0401_script.lua:114,151)") {
	HullDive hull;
	KT1_CHECK(!hull.Follows(false) && !hull.spent);       // up since it was built: the first dive is still to come
	KT1_CHECK(hull.Follows(true) && hull.Follows(true));  // as long as it stays down
	KT1_CHECK(!hull.Follows(false) && hull.spent);
	KT1_CHECK(!hull.Follows(true) && !hull.Follows(false) && !hull.Follows(true));
}

KT1_CASE("SUBDIVE-NORMAL", "not following keeps the normal depth, lifted only to floor + clearance in shallows") {
	KT1_CHECK(std::fabs(TargetHeight(-20.0f, -2.6f, 0.26f, 0.0f) - (-2.6f)) < 1e-6f);
	KT1_CHECK(std::fabs(TargetHeight(-3.0f, -5.2f, 0.26f, 0.0f) - (-2.74f)) < 1e-6f);
}
