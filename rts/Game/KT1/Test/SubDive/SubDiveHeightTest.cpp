/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/SubDiveHeight.h, engine-free: a fully dived seabed-following submarine rides the floor contour at
// any depth; any other submarine holds its dive depth, lifted only in shallows (03-119).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/SubDive/SubDiveHeight.h"

using namespace KT1::Core::SubDive;

KT1_CASE("SUBDIVE-FOLLOW-DEEP", "following in deep water follows the floor + clearance, not the fixed dive depth") {
	KT1_CHECK(std::fabs(TargetHeight(-20.0f, -5.2f, 0.26f, true) - (-19.74f)) < 1e-6f);
}

KT1_CASE("SUBDIVE-FOLLOW-CLAMP", "following in shallows sits floor + clearance, never above the surface") {
	KT1_CHECK(std::fabs(TargetHeight(-1.0f, -5.2f, 0.26f, true) - (-0.74f)) < 1e-6f);
	KT1_CHECK_EQ(TargetHeight(1.0f, -5.2f, 0.26f, true), 0.0f);
}

KT1_CASE("SUBDIVE-NORMAL", "not following keeps the normal depth, lifted only to floor + clearance in shallows") {
	KT1_CHECK(std::fabs(TargetHeight(-20.0f, -2.6f, 0.26f, false) - (-2.6f)) < 1e-6f);
	KT1_CHECK(std::fabs(TargetHeight(-3.0f, -5.2f, 0.26f, false) - (-2.74f)) < 1e-6f);
}
