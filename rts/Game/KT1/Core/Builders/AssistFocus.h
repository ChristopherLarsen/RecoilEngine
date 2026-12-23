/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: which guard order can contribute work now (ECO-006 R3, ORD-005).

#pragma once

#include <cstdint>

namespace KT1::Core::Builders {

// An internal follow move can precede the active guard. A player's move, a wait,
// another guard or a repair already in progress must not lend power to later orders.
template<class Queue>
int32_t ActiveGuard(const Queue& orders, int look, int guard, int move)
{
	for (const auto& order : orders) {
		if (look-- <= 0) break;
		if (order.GetID() == move && order.IsInternalOrder()) continue;
		if (order.GetID() == guard && order.GetNumParams() > 0) return static_cast<int32_t>(order.GetParam(0));
		break;
	}
	return -1;   // DESIGN: no active guard
}

// CMD-007 R9: a drone can retain its assignment after the engine drops a
// repair on a healthy host. A new player order takes priority immediately.
template<class Queue>
bool AssistsUpgrade(const Queue& orders, int32_t target, bool assigned, int guard, int move, int repair)
{
	if (orders.empty()) return assigned;
	const auto& first = orders.front();
	if (assigned && first.GetID() == repair && first.GetNumParams() == 1 && first.GetParam(0) == target) return true;
	// PARITY:faf-re CUnitRepairTask.cpp:417-433: a guard's repair of its charge turns to what the charge upgrades into
	if (orders.size() > 1 && first.GetID() == repair && first.IsInternalOrder() && first.GetNumParams() == 1 && first.GetParam(0) == target) {
		const auto& second = *(orders.begin() + 1);
		return second.GetID() == guard && second.GetNumParams() > 0 && second.GetParam(0) == target;
	}
	constexpr int LOOK = 2;   // DESIGN: guard can sit behind one internal follow move
	return ActiveGuard(orders, LOOK, guard, move) == target;
}

} // namespace KT1::Core::Builders
