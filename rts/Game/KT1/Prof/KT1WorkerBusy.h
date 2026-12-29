/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FrameBench: how long each worker thread ran tasks. Header only, for ThreadPool.cpp is linked into tools without the game.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace KT1::WorkerBusy {
	struct alignas(64) Slot { std::atomic<int64_t> ns{0}; };
	inline std::atomic<bool> on{false};
	inline std::array<Slot, 64> slots;
	inline thread_local int depth = 0;           // a task may run others while it waits: their time is its own
	struct Task {
		Slot* slot;
		std::chrono::steady_clock::time_point from;
		explicit Task(int thread): slot(on.load(std::memory_order_relaxed) && thread > 0 && thread < 64 && depth == 0 ? &slots[thread] : nullptr) {
			++depth;
			if (slot != nullptr) from = std::chrono::steady_clock::now();
		}
		~Task() {
			--depth;
			if (slot != nullptr)
				slot->ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count(), std::memory_order_relaxed);
		}
	};
	inline int64_t Sum() {
		int64_t sum = 0;
		for (const Slot& s : slots) sum += s.ns.load(std::memory_order_relaxed);
		return sum;
	}
}
