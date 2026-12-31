/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/SteerNow.h, engine-free: an order's first steps at 10 steps a second, and nothing new at 30.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/SteerNow.h"

using namespace KT1::Core::Move;

namespace {
struct Dir { float x, z; };
constexpr int32_t AT_30 = 30, AT_10 = 10;
const Dir NONE{0, 0}, OLD{1, 0}, NEW{0, 1}, NOSE{0.6f, 0.8f};
}

KT1_CASE("MOVE-STEER-30", "at 30 steps a second nothing changes: always the avoidance's own answer, and an empty path is a choice as before") {
	for (const Dir* answer : {&NONE, &OLD, &NEW, &NOSE})
		for (const Dir* now : {&NONE, &OLD, &NEW, &NOSE})
			for (const Dir* nose : {&NONE, &OLD, &NEW, &NOSE})
				for (const bool held : {false, true})
					KT1_CHECK(&SteerBy(AT_30, held, *answer, *now, *nose) == answer);   // the same object: the same bits
	KT1_CHECK(!PathPending(AT_30, true) && !PathPending(AT_30, false));
	static_assert(!SteersNow(AT_30) && SteersNow(AT_10));
}

KT1_CASE("MOVE-STEER-10", "at 10 the first step of an order steers for its own point, not for the last order's direction and not for none") {
	KT1_CHECK(&SteerBy(AT_10, false, NONE, NEW, NOSE) == &NEW);   // it never drove
	KT1_CHECK(&SteerBy(AT_10, false, OLD, NEW, NOSE) == &NEW);
	KT1_CHECK(&SteerBy(AT_10, false, OLD, NONE, NOSE) == &NOSE);  // on its point already: it keeps its nose
	KT1_CHECK(&SteerBy(AT_10, true, OLD, NEW, NOSE) == &OLD);     // the stock weave, or on the way out of its factory
	KT1_CHECK(&SteerBy(AT_10, true, NONE, NEW, NOSE) == &NOSE);   // new from its factory, no answer yet: straight on
	KT1_CHECK(PathPending(AT_10, true) && !PathPending(AT_10, false));
}
