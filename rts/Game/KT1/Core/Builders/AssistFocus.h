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

} // namespace KT1::Core::Builders
