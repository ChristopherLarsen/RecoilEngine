/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/ShipDepth.h, engine-free: how near a shore a naval class may come (parity row MO5a).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/ShipDepth.h"

using namespace KT1::Core::Move;

namespace {
// a beach: square x has its highest ground 2 elmos lower for each square away from the water line at x = 0
float Beach(int x, int) { return -2.0f * static_cast<float>(x); }

// the first square a class of this many cells may stand in, coming from the deep side
int Nearest(int cells, float minDepth) {
	int at = 60;
	while (DeepEnough(at - 1 - cells / 2, at - 1 + cells - 1 - cells / 2, 0, cells - 1, minDepth, Beach)) --at;
	return at;
}
}

KT1_CASE("MOVE-SHIP-DEPTH", "every square under the class's cells is deep enough, so a wider class turns back farther out") {
	// 12 elmos of water begin at square 6; the class's shore side reaches cells / 2 squares ahead
	KT1_CHECK(Nearest(1, 12.0f) == 6);
	KT1_CHECK(Nearest(4, 12.0f) == 8);
	KT1_CHECK(Nearest(6, 12.0f) == 9);
	KT1_CHECK(Nearest(11, 12.0f) == 11);
	// the 3 x 3 class needs 2 elmos only
	KT1_CHECK(Nearest(3, 2.0f) == 2);
}

KT1_CASE("MOVE-SHIP-STEP-BOX", "a hull longer than its class's cells is not stopped by the ground under its bow") {
	KT1_CHECK(ShipStepSide(108.0f, 11, 8.0f) == 88.0f);
	KT1_CHECK(ShipStepSide(5.0f, 4, 8.0f) == 5.0f);
}

KT1_CASE("MOVE-TIGHT-START", "a unit that does not fit where it stands gets out within 8 cells, no farther") {
	KT1_CHECK(NearStart(8, -8));
	KT1_CHECK(!NearStart(9, 0));
	KT1_CHECK(!NearStart(0, -9));
}
