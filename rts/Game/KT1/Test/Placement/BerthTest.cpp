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

KT1_CASE("PLC-BERTH-WAY", "a hull beside the dock goes straight on along its berth until it is past, whatever the goal; no detour when the goal lies ahead") {
	const auto is = [](std::optional<BerthOffset> o, float x, float z) { return o.has_value() && o->x == x && o->z == z; };
	KT1_CHECK(is(BerthWay({-34, -6}, {0, 1}, {90, 261}, 0, 100), -34, 100));      // rally on the dock's far side
	KT1_CHECK(is(BerthWay({-34, -6}, {0, -1}, {90, -261}, 0, 100), -34, -100));   // it lies facing the back
	KT1_CHECK(is(BerthWay({-34, -6}, {0, 1}, {-34, 80}, 0, 100), -34, 100));      // a goal still beside the dock
	KT1_CHECK(!BerthWay({-34, -6}, {0, 1}, {-34, 169}, 0, 100).has_value());
	KT1_CHECK(is(BerthWay({6, 34}, {1, 0}, {261, -90}, 1, 100), 100, 34));        // the yard faces east
}

KT1_CASE("PLC-BERTH-TURN", "the berth turns with the yard as its exit points do") {
	const auto is = [](BerthOffset o, float x, float z) { return o.x == x && o.z == z; };
	KT1_CHECK(is(TurnBerth(-14, 6, 0), -14, 6));
	KT1_CHECK(is(TurnBerth(-14, 6, 1), 6, 14));
	KT1_CHECK(is(TurnBerth(-14, 6, 2), 14, -6));
	KT1_CHECK(is(TurnBerth(-14, 6, 3), -6, -14));
}

KT1_CASE("PLC-GANTRY-TOWER", "a hull built on a Gantry stands clear in front of the tower, its centre over the pad; an aircraft too long for that is built above the tower") {
	const auto is = [](PadPlace p, float ahead, float lift) { return p.ahead == ahead && p.lift == lift; };
	KT1_CHECK(is(ClearOfTower(-16, 31, 12, 23, false), 0, 0));    // short: in the middle
	KT1_CHECK(is(ClearOfTower(-16, 31, 30, 23, false), 16, 0));   // its stern 2 in front of the tower
	KT1_CHECK(is(ClearOfTower(-16, 31, 50, 23, false), 23, 0));   // a ground unit never stands off the pad
	KT1_CHECK(is(ClearOfTower(-16, 31, 32, 23, true), 18, 0));
	KT1_CHECK(is(ClearOfTower(-14, 60, 76, 23, true), 0, 62));
}
