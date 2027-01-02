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

KT1_CASE("PATH-QUEUE", "each army plans its oldest requests independently, and the order never depends on how the work lies") {
	// Even and odd request IDs are from separate armies, with one ownerless request in slot 2.
	const auto team = [](int id) { return id == 10 ? 2 : id % 2; };
	const auto idOf = [](int id) { return id; };
	int counts[3] = {};
	std::vector<int> work = {8, 10, 5, 7, 3, 2, 1};
	const std::vector<int> newestFirst = {10, 8, 7, 5, 3, 2, 1};
	Select(work, counts, 0, team, idOf);
	KT1_CHECK(work == newestFirst);
	work = {1, 7, 2, 10, 3, 8, 5};   // the same requests, as other threads came first
	Select(work, counts, 4, team, idOf);
	KT1_CHECK(work == newestFirst);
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

KT1_RATE_CASE("PATH-CAP-RATE", "a burst of one army is planned in the same time at both rates, and a small order in one step") {
	const int sps = testCase.StepsPerSecond();
	const int cap = CapPerStep(20, sps);
	KT1_CHECK_EQ(cap * sps, 600);
	KT1_CHECK_EQ(CapPerStep(0, sps), 0);   // no limit stays no limit
	const auto stepsFor = [cap](int units) {
		std::vector<int> waiting;
		for (int id = 0; id < units; ++id) waiting.push_back(id);
		int counts[1] = {}, steps = 0;
		for (; !waiting.empty(); ++steps) {
			std::vector<int> work = waiting;
			Select(work, counts, cap, [](int) { return 0; }, [](int id) { return id; });
			waiting.erase(waiting.begin(), waiting.begin() + static_cast<std::ptrdiff_t>(work.size()));
		}
		return steps;
	};
	KT1_CHECK_EQ(stepsFor(10), 1);
	const float burst = static_cast<float>(stepsFor(500)) / sps;   // 500 at 600 a second, in whole steps
	KT1_CHECK(burst > 0.83f && burst < 0.91f);
}
