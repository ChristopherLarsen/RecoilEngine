/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: see TurnActions.h.

#include "TurnActions.h"

#include <algorithm>

#include "QueueRules.h"

namespace KT1::Core::Orders {

void StripEntries(const TurnUnit& unit, int32_t below, std::vector<TurnStrip>& out) {
	const std::span<const OrderView> queue(unit.queue.data(), unit.numQueue);
	const int32_t end = std::min<int32_t>(below, unit.numQueue);
	int32_t index = 0;
	for (int32_t i = 0; i < end; ++i) {
		const bool unarmed = (unit.unarmedAttacks & (1u << i)) != 0;
		if (RemovesEngineWork(queue, i, unit.own, unarmed, false))
			out.push_back({unit.unit, index++, queue[i].tag});
	}
}

} // namespace KT1::Core::Orders
