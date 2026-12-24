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

KT1_CASE("CARRY-DROP-FROM-REST", "a unit let go by a transport that hangs still falls to the ground, though the drag stops all that is slow") {
	float y = 12.0f, vy = 0.0f;
	const float pull = -0.04f;   // gravity 0.144 a step at a fall speed of 0.3
	int steps = 0;
	for (; steps < 400; ++steps) {   // 12 elmos at 0.04 a step: 300 steps
		vy = FallSpeed(0.0f, pull);   // the drag took everything
		const auto step = CargoDrop(y, vy, 0.0f);
		y += step.dy;
		if (step.landed) break;
	}
	KT1_CHECK(steps < 400 && y == 0.0f);
	KT1_CHECK(FallSpeed(-1.0f, pull) == -1.0f);   // a fast fall keeps its speed
	KT1_CHECK(FallSpeed(0.5f, pull) == pull);     // and nothing falls upwards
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

#include "Game/KT1/Core/AirMove/IdleLanding.h"
#include "Game/KT1/Core/Carry/HoverHeight.h"

KT1_CASE("CARRY-DS50-TRANSPORT-HOVER", "DS-000050: the baked load height is the transport hover height, and a hover hold lowers despite the cargo's landing veto") {
	// t1_air_trans_a: supcom_air_load_height 32 (the original's TransportHoverHeight 4 x 8), no own key
	KT1_CHECK_EQ(TransportHoverHeightOf(std::nullopt, 32.0f), 32.0f);
	KT1_CHECK_EQ(TransportHoverHeightOf(std::nullopt, 48.0f), 48.0f);
	KT1_CHECK_EQ(TransportHoverHeightOf(20.0f, 32.0f), 20.0f);    // an explicit key wins
	KT1_CHECK_EQ(TransportHoverHeightOf(std::nullopt, std::nullopt), 0.0f);   // not a transport: lands
	namespace AM = KT1::Core::AirMove;
	// loaded: dontLand is set; a hover hold still lowers, it never touches down
	KT1_CHECK(AM::MayDescend(0, true, true, true));
	// empty or no hover height: the veto still stops it
	KT1_CHECK(!AM::MayDescend(0, true, true, false));
	KT1_CHECK(AM::MayDescend(0, true, false, false));
	KT1_CHECK(!AM::MayDescend(-1, true, true, true));
	KT1_CHECK(!AM::MayDescend(0, false, true, true));
	// the idle lowering holds at the hover height instead of landing
	KT1_CHECK(HoverInsteadOfLand(32.0f, false, 1));
	KT1_CHECK(!HoverInsteadOfLand(32.0f, false, 0));
}
