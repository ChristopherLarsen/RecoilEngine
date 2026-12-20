/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 seabed tread cases (tread-seabed): tracks on land and at the shoreline, none once the ground is under water.

#include "Game/KT1/Core/TerrainTypes/SeabedTreads.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::TerrainTypes;
} // namespace

KT1_CASE("TT-TREADS-SEABED", "an amphibious unit leaves tracks on land and none on the seabed") {
	KT1_CHECK(TreadsOnGround(40.0f));
	KT1_CHECK(TreadsOnGround(0.0f));       // the shoreline itself is land
	KT1_CHECK(!TreadsOnGround(-0.5f));
	KT1_CHECK(!TreadsOnGround(-120.0f));
	KT1_CHECK(!TreadsOnGround(5.0f, 10.0f)); // a raised water level covers it
}
