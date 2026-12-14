/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IntelCoverage/FieldReach.h, engine-free: 12-006 which units stand in a cloak field's circle, and when the field's look is shown.

#include "../KT1Test.h"

#include "Game/KT1/Core/IntelCoverage/FieldReach.h"

using namespace KT1::Core::IntelCoverage;

KT1_CASE("INT-FIELD-REACH", "12-006 a point is in a circle on and inside its edge; no radius holds nothing") {
	KT1_CHECK(InCircle(0.0f, 0.0f, 0.0f, 0.0f, 10.0f));
	KT1_CHECK(InCircle(6.0f, 8.0f, 0.0f, 0.0f, 10.0f));      // on the edge
	KT1_CHECK(!InCircle(6.1f, 8.0f, 0.0f, 0.0f, 10.0f));
	KT1_CHECK(InCircle(105.0f, 205.0f, 100.0f, 200.0f, 8.0f));
	KT1_CHECK(!InCircle(0.0f, 0.0f, 0.0f, 0.0f, 0.0f));
	KT1_CHECK(!InCircle(0.0f, 0.0f, 0.0f, 0.0f, -5.0f));
}

KT1_CASE("INT-FIELD-SHOWN", "12-006 a unit shows the cloak look from its own cloak or from a field") {
	KT1_CHECK(!CloakShown(false, false));
	KT1_CHECK(CloakShown(true, false));
	KT1_CHECK(CloakShown(false, true));
	KT1_CHECK(CloakShown(true, true));
}
