/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ordinary queue edits, 11-026 and 11-028. No engine include.

#pragma once

#include <algorithm>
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

// Consume the cancellation before any callback can complete another order.
inline bool RequeueFinished(bool repeat, bool eligible, bool& removingFront) {
	const bool cancelled = std::exchange(removingFront, false);
	return !cancelled && repeat && eligible;
}

} // namespace KT1::Core::Orders
