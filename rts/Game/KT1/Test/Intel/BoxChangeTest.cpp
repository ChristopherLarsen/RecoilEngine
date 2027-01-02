/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Intel core case: the squares a circle's box leaves and enters (kt1ruleslight 32).

#include <map>
#include <utility>

#include "Game/KT1/Core/Intel/BoxChange.h"
#include "Game/KT1/Test/KT1Test.h"

KT1_CASE("INTEL-BOX-CHANGE", "what a moved box leaves and enters, each square once, is what taking all out and putting all in gives") {
	using KT1::Core::Intel::OnlyIn;
	using KT1::Core::Intel::SquareSpan;
	const auto has = [](const SquareSpan& s, long long x, long long z) { return x >= s.x0 && x <= s.x1 && z >= s.z0 && z <= s.z1; };
	const SquareSpan a{-2, 1, 3, 5};
	int bad = 0, pairs = 0;
	for (long long x0 = -5; x0 <= 3; ++x0) for (long long x1 = x0; x1 <= 4; ++x1)
		for (long long z0 = 1; z0 <= 7; ++z0) for (long long z1 = z0; z1 <= 8; ++z1) {
			const SquareSpan b{x0, x1, z0, z1};
			for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}}) {
				std::map<std::pair<long long, long long>, int> met;
				OnlyIn(from, to, [&](long long x, long long z) { ++met[{x, z}]; });
				for (long long x = -7; x <= 6; ++x) for (long long z = -1; z <= 10; ++z) {
					const auto it = met.find({x, z});
					bad += (it == met.end() ? 0 : it->second) != (has(from, x, z) && !has(to, x, z) ? 1 : 0);
				}
				++pairs;
			}
		}
	KT1_CHECK(bad == 0 && pairs > 2000);
	int same = 0;
	OnlyIn(a, a, [&](long long, long long) { ++same; });
	KT1_CHECK(same == 0);
}
