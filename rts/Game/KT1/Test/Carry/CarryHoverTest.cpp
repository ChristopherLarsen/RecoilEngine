/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry hover cases (MOV-015 v5): the original's ShouldHoverInsteadOfLand and the idle lowering's target height, by hand.

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Carry;
}

KT1_CASE("CARRY-DROP-TOUCHDOWN", "03-025/026 a drop reaches the new ground exactly on the crossing frame") {
	const auto flight = CargoDrop(12, -3, 8);
	KT1_CHECK(!flight.landed && flight.dy == -3);
	const auto hit = CargoDrop(9, -4, 8);
	KT1_CHECK(hit.landed && hit.dy == -1);
	const auto water = CargoDrop(2, -2, 0);
	KT1_CHECK(water.landed && water.dy == -2);
	const auto rise = CargoDrop(2, -3, 4);
	KT1_CHECK(rise.landed && rise.dy == 2);
}

KT1_CASE("CARRY-HOVER", "a transport with a hover height hovers while loading or loaded, else it lands") {
	KT1_CHECK(!HoverInsteadOfLand(33, false, 0));
	KT1_CHECK(HoverInsteadOfLand(33, false, 2));
	KT1_CHECK(HoverInsteadOfLand(33, true, 0));
	KT1_CHECK(!HoverInsteadOfLand(0, true, 3));
	KT1_CHECK(!HoverInsteadOfLand(-1, true, 1));
}

KT1_CASE("CARRY-HOVER-END", "the last unload keeps the hover only while the order is still loading; it lands once the order is gone") {
	KT1_CHECK(HoverInsteadOfLand(33, true, 0));    // the last unit is out but the unload order is still at the head
	KT1_CHECK(!HoverInsteadOfLand(33, false, 0));  // the order popped: no loading, nothing aboard
}

KT1_CASE("CARRY-HOVER-HEIGHT", "the idle lowering's target height never goes below the transport hover height") {
	KT1_CHECK_EQ(IdleTargetHeight(2, 33), 33.0f);
	KT1_CHECK_EQ(IdleTargetHeight(40, 33), 40.0f);
	KT1_CHECK_EQ(IdleTargetHeight(2, 0), 2.0f);
}
