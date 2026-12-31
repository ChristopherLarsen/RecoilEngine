/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/StepReads.h, engine-free: the check that everything is counted that changes what a ground step worked out ahead has read.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/CrowdOutside.h"
#include "Game/KT1/Core/Move/StepReads.h"

#include <array>
#include <vector>

using namespace KT1::Core::Move;

KT1_CASE("MOVE-STEP-READS-WORDS", "each changed word is told once, with its place; bytes that say nothing are left out") {
	std::array<uint32_t, 3000> a{};
	unsigned char odd[7] = {1, 2, 3, 4, 5, 6, 7};
	ReadCopies copies;
	const size_t first = copies.Keep(a.data(), sizeof(a)), second = copies.Keep(odd, sizeof(odd));
	std::vector<size_t> at;
	const auto look = [&](ReadCopies::Skip skip) {
		at.clear();
		return copies.Look(first, a.data(), sizeof(a), skip, [&](size_t i) { at.push_back(i); });
	};
	KT1_CHECK(look({}) == 0);
	a[0] = a[1500] = a[2999] = 7;
	KT1_CHECK(look({}) == 3 && at == std::vector<size_t>({0, 6000, 11996}));
	KT1_CHECK(look({}) == 0);
	a[10] = a[12] = 1;
	KT1_CHECK(look({40, 44}) == 1 && at == std::vector<size_t>({48}));
	odd[6] = 9;                                    // the last word is not whole
	size_t last = 0;
	KT1_CHECK(copies.Look(second, odd, sizeof(odd), {}, [&](size_t i) { last = i; }) == 1 && last == 4);
}

KT1_CASE("MOVE-STEP-READS-COUNT", "a write to another unit without its count is found, and one with its count is not a flaw") {
	for (const bool counts: {true, false}) {       // false: the counted place taken out
		uint32_t other = 1;
		ReadCopies copies;
		const size_t place = copies.Keep(&other, sizeof(other));
		const StepCount count{crowdOutside};
		crowdUnit = 5;                             // the turn of unit 5 writes to unit 6
		other = 2;
		if (counts)
			CrowdTouch(6);
		const bool differs = copies.Look(place, &other, sizeof(other), {}, [](size_t) {}) == 1;
		KT1_CHECK(differs && count.Counted(crowdOutside, false) == counts);
		crowdUnit = NO_GROUND_STEP;
	}
	KT1_CHECK(StepCount{crowdOutside}.Counted(crowdOutside, true));
}
