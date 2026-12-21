/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Common/MidRect.h"

namespace CC = KT1::Core::Common;

KT1_CASE("SEARCH-MID-POINT", "DS-000146: a search by mid point finds a unit whose position is outside and whose mid point is inside") {
	// a 100-elmo search round the origin; the unit stands at x = 110 with its mid point 20 elmos back, at x = 90
	const float r = 100.0f;
	KT1_CHECK(!CC::InRect(110.0f, 0.0f, -r, -r, r, r));   // by position: lost
	KT1_CHECK(CC::InRect(90.0f, 0.0f, -r, -r, r, r));     // by mid point: found
	KT1_CHECK(CC::InRect(-r, r, -r, -r, r, r));           // the edge counts
	KT1_CHECK(!CC::InRect(0.0f, 100.5f, -r, -r, r, r));
}

KT1_CASE("SEARCH-MID-FILED", "DS-000146: a unit is filed over every quad that can hold its mid point") {
	// a volume offset that cancels the mid offset leaves a volume reach shorter than the way to the mid point
	KT1_CHECK_EQ(CC::FiledReach(12.0f, 0.0f, 0.0f, 30.0f), 30.0f);
	KT1_CHECK_EQ(CC::FiledReach(40.0f, 0.0f, 0.0f, 30.0f), 40.0f);
}
