/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/PathQueue.h"

using namespace KT1::Core::PathQueue;

KT1_CASE("PATH-CAP", "only a complete nonnegative mod option overrides the per-army request cap") {
	KT1_CHECK_EQ(ParseCap("0", 20), 0);
	KT1_CHECK_EQ(ParseCap("7", 20), 7);
	KT1_CHECK_EQ(ParseCap("", 20), 20);
	KT1_CHECK_EQ(ParseCap("0x", 20), 20);
	KT1_CHECK_EQ(ParseCap("-1", 20), 20);
	KT1_CHECK_EQ(ParseCap("-0", 20), 20);
	KT1_CHECK_EQ(ParseCap("4294967296", 20), 20);
}

KT1_CASE("PATH-QUEUE", "each army plans its oldest requests independently and unlimited work preserves order") {
	// Even and odd request IDs are from separate armies, with one ownerless request in slot 2.
	const auto team = [](int id) { return id == 10 ? 2 : id % 2; };
	const auto idOf = [](int id) { return id; };
	int counts[3] = {};
	std::vector<int> work = {8, 10, 5, 7, 3, 2, 1};
	const auto original = work;
	Select(work, counts, 0, team, idOf);
	KT1_CHECK(work == original);
	Select(work, counts, 4, team, idOf);
	KT1_CHECK(work == original);
	Select(work, counts, 2, team, idOf);
	KT1_CHECK((work == std::vector<int>{1, 2, 3, 8, 10}));
}

KT1_CASE("PATH-CONTINUATION", "only unfinished routes use queue slots and scratch paths refine without a unit") {
	KT1_CHECK(NextSegment(false, 0, false, true, true) == Refinement::None);
	KT1_CHECK(NextSegment(false, 2, true, true, true) == Refinement::None);
	KT1_CHECK(NextSegment(true, 3, false, true, true) == Refinement::None);
	KT1_CHECK(NextSegment(true, 3, true, true, true) == Refinement::Queued);
	KT1_CHECK(NextSegment(true, 2, false, true, true) == Refinement::Queued);
	KT1_CHECK(NextSegment(true, 1, false, true, false) == Refinement::Immediate);
	KT1_CHECK(NextSegment(true, 0, false, false, true) == Refinement::Immediate);
}
