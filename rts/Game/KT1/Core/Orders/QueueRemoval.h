/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ordinary queue edits, 11-026 and 11-028. No engine include.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace KT1::Core::Orders {

// Finishing the active order can immediately start the next one. Remove
// all selected tail entries first and leave the active entry for its normal
// cleanup, completion events and transition to the first surviving order.
template<class Queue, class Selected, class OnRemove>
bool RemoveQueued(Queue& q, Selected selected, OnRemove onRemove) {
	if (q.empty()) return false;
	const auto remove = [&](const auto& order) {
		if (!selected(order)) return false;
		onRemove(order);
		return true;
	};
	const bool front = remove(q.front());
	q.erase(std::remove_if(q.begin() + 1, q.end(), remove), q.end());
	return front;
}

// DS-000042 (parity: faf-re IAiCommandDispatchImpl.cpp, removing the head Guard interrupts its child repair/capture
// tasks with TaskInterruptSubtasks). Our assist work sits as internal entries at the queue front, ahead of the order
// that spawned it. Returns how many leading internal entries belong to a removed owner: the run before the first
// non-internal entry, when that entry is selected and owns such work; else 0. The caller removes those too.
template<class Queue, class Selected, class Internal, class Owns>
std::size_t OwnedLeadOnRemoval(const Queue& q, Selected selected, Internal internal, Owns owns) {
	std::size_t n = 0;
	while (n < q.size() && internal(q[n])) ++n;
	if (n == 0 || n == q.size() || !owns(q[n]) || !selected(q[n])) return 0;
	return n;
}

// 11-073: the current order is still at index 0 until FinishCommand.
// An empty queue and a wait never set a fresh navigation goal.
template<class Queue, class Wait>
bool StopOnRemoval(const Queue& q, Wait wait) {
	return q.size() == 1 || (q.size() > 1 && wait(q[1]));
}

// The engine still publishes UnitCmdDone for a suspended or removed
// command. Only its own callback must skip the normal waypoint follow-up.
template<class Cmd>
class InterruptedOrder {
	inline static thread_local const Cmd* current = nullptr;
	const Cmd* previous;
public:
	explicit InterruptedOrder(const Cmd& order) : previous(std::exchange(current, &order)) {}
	~InterruptedOrder() { current = previous; }
	InterruptedOrder(const InterruptedOrder&) = delete;
	static bool Is(const Cmd& order) { return current == &order; }
};

// A move that failed ends through the ordinary finish, which first stops the unit: by its UnitCmdDone the move type says Done, no longer
// Failed. While one of these lives, the move of that tag counts as failed; an order finished inside the same callback has its own tag.
class FailedMove {
	inline static thread_local const FailedMove* current = nullptr;
	const FailedMove* previous;
	uint32_t tag;
public:
	explicit FailedMove(uint32_t tag) : previous(std::exchange(current, this)), tag(tag) {}
	~FailedMove() { current = previous; }
	FailedMove(const FailedMove&) = delete;
	static bool Is(uint32_t tag) {
		for (const FailedMove* f = current; f != nullptr; f = f->previous) {
			if (f->tag == tag) return true;
		}
		return false;
	}
};

// Consume the cancellation before any callback can complete another order.
inline bool RequeueFinished(bool repeat, bool eligible, bool& removingFront) {
	const bool cancelled = std::exchange(removingFront, false);
	return !cancelled && repeat && eligible;
}

} // namespace KT1::Core::Orders
