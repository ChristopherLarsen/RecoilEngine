/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Intel two-phase Decide (mod option supcomintelpar): the job split and the commit order give the same result for any
// thread count and any job order.
// Runs the code Intel::RunParallel runs for groups, slots and commit (Core/Move/TwoPhase.h) with a stand-in decision, since the
// real one needs the engine. It does NOT prove that Intel::Decide writes only its own state: that takes a game run, the sync
// checksum with 1 and with n threads, before supcomintelpar is turned on (march-speed NOTES.md).
// Engine-free, integer-seeded, nothing timed.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "Game/KT1/Core/Move/JobRange.h"
#include "Game/KT1/Core/Move/TwoPhase.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

constexpr int GROUP = 16;   // Intel::PAR_GROUP
constexpr int ARMIES = 4;

struct Out { int a = 0; unsigned char now = 0; bool also = false; };

// a stand-in for one decision: reads only (unit, army, frame), writes only its own state and its slot
unsigned char Decision(int unit, int a, int f) { return (unsigned char)((unit * 31u + a * 17u + f * 7u) % 3u); }

struct Run {
	std::vector<unsigned char> st;            // per (unit, army) state: the pair's own, written in the compute phase
	std::vector<int> ev;                      // the commit's event list
	uint64_t digest = 0;
	bool operator==(const Run& o) const { return st == o.st && ev == o.ev && digest == o.digest; }
};

// jobOrder: the order jobs are handed out; threads: how many run at once
Run RunOnce(int n, int f, int threads, uint32_t seed) {
	Run r;
	r.st.assign(size_t(n) * ARMIES, 9);
	KT1::Core::Move::TwoPhase<Out> phases;
	phases.Prepare(n, GROUP, ARMIES);
	const int jobs = KT1::Core::Move::JobCount(n, GROUP);
	std::vector<int> order(static_cast<size_t>(jobs));
	for (int j = 0; j < jobs; ++j) order[size_t(j)] = j;
	uint32_t s = seed;
	for (int j = jobs - 1; j > 0; --j) { s = s * 1664525u + 1013904223u; std::swap(order[size_t(j)], order[size_t((s >> 8) % uint32_t(j + 1))]); }
	std::atomic<int> next{0};
	auto worker = [&]() {
		for (;;) {
			const int k = next.fetch_add(1);
			if (k >= jobs) return;
			phases.Compute(order[size_t(k)], [&](int i, Out* out, int* outN) {
				for (int a = 0; a < ARMIES; ++a) {
					const unsigned char now = Decision(i, a, f);
					unsigned char& st = r.st[size_t(i) * ARMIES + size_t(a)];
					const bool changed = st != now;
					st = now;
					if (changed) out[(*outN)++] = Out{a, now, (i + a) % 2 == 0};
				}
			});
		}
	};
	std::vector<std::thread> pool;
	for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
	worker();
	for (auto& t : pool) t.join();
	phases.Commit([&](int i, const Out& o) {
		r.ev.push_back(i); r.ev.push_back(o.a); r.ev.push_back(o.now + 4 * (o.also ? 1 : 0));
		r.digest = r.digest * 1099511628211ull + uint64_t(i * 131 + o.a * 7 + o.now + (o.also ? 3 : 0));
	});
	return r;
}

} // namespace

KT1_CASE("INT-PAR-JOBS", "job groups cover every unit exactly once, for sizes around the group width") {
	const int sizes[] = {0, 1, 2, 15, 16, 17, 31, 32, 33, 500, 2000};
	for (const int n : sizes) {
		std::vector<int> seen(size_t(n), 0);
		const int jobs = KT1::Core::Move::JobCount(n, GROUP);
		for (int j = 0; j < jobs; ++j) KT1::Core::Move::RunGroup(n, GROUP, j, [&](int i) { ++seen[size_t(i)]; });
		for (int i = 0; i < n; ++i) KT1_CHECK_MSG(seen[size_t(i)] == 1, "unit " + std::to_string(i) + " of " + std::to_string(n) + " ran " + std::to_string(seen[size_t(i)]) + " times");
	}
}

KT1_CASE("INT-PAR-SAME-1-N", "state, event list and digest are the same for 1, 2, 3, 8 threads and any job order") {
	const int sizes[] = {1, 15, 16, 17, 50, 500, 2000};
	for (const int n : sizes) {
		for (int f = 0; f < 3; ++f) {
			const Run base = RunOnce(n, f, 1, 1u);
			KT1_CHECK_MSG(!base.ev.empty(), "no events at n=" + std::to_string(n));
			for (const int threads : {2, 3, 8})
				for (uint32_t seed = 1; seed <= 3; ++seed)
					KT1_CHECK_MSG(RunOnce(n, f, threads, seed) == base,
						"n=" + std::to_string(n) + " f=" + std::to_string(f) + " threads=" + std::to_string(threads) + " seed=" + std::to_string(seed));
		}
	}
}

KT1_CASE("INT-PAR-ORDER", "the commit order is unit order, then army order") {
	const Run r = RunOnce(200, 1, 4, 7u);
	int lastUnit = -1, lastArmy = -1;
	for (size_t k = 0; k + 2 < r.ev.size(); k += 3) {
		const int u = r.ev[k], a = r.ev[k + 1];
		KT1_CHECK_MSG(u > lastUnit || (u == lastUnit && a > lastArmy), "event " + std::to_string(k / 3) + " out of order");
		lastUnit = u; lastArmy = a;
	}
}

KT1_CASE("INT-PAR-REUSE", "a second, smaller frame commits nothing of the frame before") {
	KT1::Core::Move::TwoPhase<Out> phases;
	const auto run = [&](int n, bool write) {
		phases.Prepare(n, GROUP, ARMIES);
		for (int j = 0; j < KT1::Core::Move::JobCount(n, GROUP); ++j)
			phases.Compute(j, [&](int i, Out* out, int* outN) {
				if (write || i == 3) for (int a = 0; a < ARMIES; ++a) out[(*outN)++] = Out{a, (unsigned char)(i % 3), false};
			});
		std::vector<int> got;
		phases.Commit([&](int i, const Out& o) { got.push_back(i * ARMIES + o.a); });
		return got;
	};
	const std::vector<int> all = run(40, true);
	KT1_CHECK(all.size() == size_t(40 * ARMIES));
	for (size_t k = 0; k < all.size(); ++k) KT1_CHECK(all[k] == int(k));
	KT1_CHECK(run(20, false) == (std::vector<int>{12, 13, 14, 15}));
	KT1_CHECK(run(0, true).empty());
}
