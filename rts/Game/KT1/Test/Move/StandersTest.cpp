/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move Standers: a standing unit in a mover's way (PTH-002-I) and the count that ends a stuck move.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/Standers.h"

using namespace KT1::Core::Move;

KT1_CASE("PTH-002-I-STANDER", "PTH-002 R3a: one standing unit is gone round from a distance only with the switch") {
	KT1_CHECK_EQ(StandersGoneRound(false), 2);
	KT1_CHECK_EQ(StandersGoneRound(true), 1);
}

KT1_CASE("PTH-002-I-STUCK", "PTH-002-I: with the original's rule a unit that still moves is never stuck") {
	constexpr int limit = 6;
	// at rest against an obstacle: both rules reach the limit in six slow updates and stay there
	int oldRule = 0, rest = 0;
	for (int k = 0; k < 8; k++) {
		oldRule = NextStuckCount(oldRule, true, false, limit, false);
		rest = NextStuckCount(rest, true, false, limit, true);
		KT1_CHECK_EQ(oldRule, (k < limit) ? k + 1 : limit);
		KT1_CHECK_EQ(rest, oldRule);
	}
	// sliding round a unit with little headway: the old rule counts it as stuck, the original's does not
	oldRule = rest = 0;
	for (int k = 0; k < 8; k++) {
		oldRule = NextStuckCount(oldRule, true, true, limit, false);
		rest = NextStuckCount(rest, true, true, limit, true);
	}
	KT1_CHECK_EQ(oldRule, limit);
	KT1_CHECK_EQ(rest, 0);
	// five counts at rest, then one step: from the start again; the old rule only steps down
	KT1_CHECK_EQ(NextStuckCount(5, false, true, limit, true), 0);
	KT1_CHECK_EQ(NextStuckCount(5, false, true, limit, false), 4);
	KT1_CHECK_EQ(NextStuckCount(0, false, false, limit, true), 0);
}
