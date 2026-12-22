/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <cstddef>
#include <vector>

#include "JobRange.h"

namespace KT1::Core::Move {
	// Compute in jobs, commit in order. Each item writes only its own slots, in fixed groups, so the thread count and the order
	// of the jobs change only the scheduling; the commit is serial, in item order, then slot order.
	// The caller runs the jobs 0..JobCount(n, width) - 1, on any threads, between Prepare and Commit.
	template<class Out>
	class TwoPhase {
	public:
		void Prepare(int items, int groupWidth, size_t slotsPerItem) {
			n = items; width = groupWidth; slots = slotsPerItem;
			outs.assign(size_t(n) * slots, Out{});
			counts.assign(size_t(n), 0);
		}
		// one job. decide(item, its first slot, its slot count): it adds to the count for each slot it fills, slotsPerItem at most
		template<class Decide>
		void Compute(int job, const Decide& decide) {
			RunGroup(n, width, job, [&](int i) { decide(i, &outs[size_t(i) * slots], &counts[size_t(i)]); });
		}
		// commit(item, slot)
		template<class CommitOne>
		void Commit(const CommitOne& commit) const {
			for (int i = 0; i < n; ++i)
				for (int k = 0; k < counts[size_t(i)]; ++k) commit(i, outs[size_t(i) * slots + size_t(k)]);
		}

	private:
		int n = 0, width = 1;
		size_t slots = 0;
		std::vector<Out> outs;
		std::vector<int> counts;
	};
}
