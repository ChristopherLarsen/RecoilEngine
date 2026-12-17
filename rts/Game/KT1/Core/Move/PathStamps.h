/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Physical workers increment independent query stamps. During a joined HAPFS
// batch redirect them to separate cache lines, without changing the serialized
// array, numbers returned, per-object stamps or logical search lanes.
#ifndef KT1_MOVE_PATHSTAMPS_H
#define KT1_MOVE_PATHSTAMPS_H

#include <array>
#include <atomic>
#include <cstddef>

namespace KT1::Core {

template<std::size_t N>
class PathStamps {
	using Counters = std::array<int, N>;
	struct alignas(64) Slot { int value; };
	static inline std::array<Slot, N> slots{};
	static inline std::atomic<Counters*> active{nullptr};

public:
	// Same single-writer requirement as the original array, indexed by the
	// physical thread. The dispatch and join are the synchronization points.
	static int Next(Counters& counters, int tid) {
		int& n = (active.load(std::memory_order_relaxed) == &counters) ? slots[tid].value : counters[tid];
		return n++;
	}

	// Enter and leave on the sim thread, outside the parallel region. Never
	// overlap this scope with serialization, reset or unrelated worker tasks.
	class Scope {
	public:
		Scope(Counters& counters, bool enable) {
			if (!enable || active.load(std::memory_order_relaxed)) return;
			store = &counters;
			for (std::size_t i = 0; i < N; ++i) slots[i].value = counters[i];
			active.store(store, std::memory_order_release);
		}
		~Scope() {
			if (!store) return;
			for (std::size_t i = 0; i < N; ++i) (*store)[i] = slots[i].value;
			active.store(nullptr, std::memory_order_release);
		}
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	private:
		Counters* store = nullptr;
	};
};

} // namespace KT1::Core
#endif
