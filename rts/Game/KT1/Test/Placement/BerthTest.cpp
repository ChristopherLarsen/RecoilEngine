/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A shipyard's hull lies beside the dock, clear of it, on the side of the original's build bone.

#include "Game/KT1/Core/Placement/Berth.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Placement;

KT1_CASE("PLC-BERTH-SIDE", "a hull lies on the bone's place, farther out where it would reach into the dock, and at the centre without a berth") {
	KT1_CHECK_EQ(BerthSide(-32.4f, 9.5f, 4), -32.4f);
	KT1_CHECK_EQ(BerthSide(-14.0f, 9.5f, 11), -(9.5f + 11 + BERTH_GAP));
	KT1_CHECK_EQ(BerthSide(42.0f, 6.5f, 21), 42.0f);
	KT1_CHECK_EQ(BerthSide(0.0f, 9.5f, 11), 0.0f);
	for (int beam = 1; beam <= 40; ++beam)
		for (const float bone : {-14.0f, -24.0f, 42.0f}) KT1_CHECK(std::fabs(BerthSide(bone, 9.5f, float(beam))) - beam >= 9.5f + BERTH_GAP - 0.001f);
}

KT1_CASE("PLC-BERTH-TURN", "the berth turns with the yard as its exit points do") {
	const auto is = [](BerthOffset o, float x, float z) { return o.x == x && o.z == z; };
	KT1_CHECK(is(TurnBerth(-14, 6, 0), -14, 6));
	KT1_CHECK(is(TurnBerth(-14, 6, 1), 6, 14));
	KT1_CHECK(is(TurnBerth(-14, 6, 2), 14, -6));
	KT1_CHECK(is(TurnBerth(-14, 6, 3), -6, -14));
}
