/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/PathStamps.h"

#include <random>
#include <thread>

KT1_CASE("PATHSTAMPS-SEQUENCE", "gapped lanes, prior histories, repeated and nested batches preserve every stamp") {
	using Stamps = KT1::Core::PathStamps<32>;
	std::array<int, 32> plain{}, actual{}, excluded{};
	std::mt19937 rng(37201);
	for (int& n: plain) n = int(rng() % 100000) - 50000;
	actual = plain;
	bool valid = true;
	const auto before = KT1::Test::AllocationCount();
	for (int batch = 0; batch < 10000; ++batch) {
		const bool on = (rng() & 1) != 0;
		const auto initial = actual;
		{
			Stamps::Scope use(actual, on);
			const int count = rng() % 512;
			for (int i = 0; i < count; ++i) {
				const int tid = rng() % 32;
				valid &= Stamps::Next(actual, tid) == plain[tid]++;
			}
			if (on) valid &= actual == initial;
			else valid &= actual == plain;
			Stamps::Scope inner(actual, on);
			valid &= Stamps::Next(actual, 0) == plain[0]++;
			valid &= Stamps::Next(excluded, 0) == batch;
		}
		valid &= actual == plain && excluded[0] == batch + 1;
	}
	const bool stable = before == KT1::Test::AllocationCount();
	KT1_CHECK(valid && stable);
}

KT1_CASE("PATHSTAMPS-THREADS", "unequal work on eight threads commits the exact counters after each join") {
	using Stamps = KT1::Core::PathStamps<8>;
	std::array<int, 8> actual{}, expected{};
	std::array<std::thread, 8> threads;
	std::array<int, 8> errors{};
	bool valid = true;
	for (int batch = 0; batch < 20; ++batch) {
		{
			Stamps::Scope use(actual, batch % 2 == 0);
			for (int i = 7; i >= 0; --i) {
				threads[i] = std::thread([&, i] {
					for (int j = 0; j < (i + 1) * 5000; ++j)
						errors[i] += Stamps::Next(actual, i) != expected[i]++;
				});
			}
			for (auto& t: threads) t.join();
		}
		valid &= actual == expected;
		for (int n: errors) valid &= n == 0;
	}
	KT1_CHECK(valid);
}
