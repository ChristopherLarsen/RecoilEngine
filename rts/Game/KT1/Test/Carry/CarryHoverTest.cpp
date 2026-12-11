/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry hover cases (MOV-015 v5): the original's ShouldHoverInsteadOfLand and the idle lowering's target height, by hand.

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Carry;
}

KT1_CASE("CARRY-HOVER", "a transport with a hover height hovers while loading or loaded, else it lands") {
	KT1_CHECK(!HoverInsteadOfLand(33, false, 0));
	KT1_CHECK(HoverInsteadOfLand(33, false, 2));
	KT1_CHECK(HoverInsteadOfLand(33, true, 0));
	KT1_CHECK(!HoverInsteadOfLand(0, true, 3));
	KT1_CHECK(!HoverInsteadOfLand(-1, true, 1));
}

KT1_CASE("CARRY-HOVER-HEIGHT", "the idle lowering's target height never goes below the transport hover height") {
	KT1_CHECK_EQ(IdleTargetHeight(2, 33), 33.0f);
	KT1_CHECK_EQ(IdleTargetHeight(40, 33), 40.0f);
	KT1_CHECK_EQ(IdleTargetHeight(2, 0), 2.0f);
}
