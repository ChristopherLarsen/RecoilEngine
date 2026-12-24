/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the facts of one tracking pass, ascending unit id: the movers' (read as they were found) and those of the
// tracked units that are no mover now. No engine include.

#ifndef KT1_CORE_ORDERS_TRACK_FACTS_LIST_H
#define KT1_CORE_ORDERS_TRACK_FACTS_LIST_H

#include <vector>

#include "TrackStep.h"

namespace KT1::Core::Orders {

// `movers` and `tracked` ascend, no unit twice in either. `read(unit, facts)`: false when there is no such unit
template<class Tracked, class Read>
void ListFacts(const std::vector<TrackFacts>& movers, const Tracked& tracked, Read read, std::vector<TrackFacts>& out) {
	out.clear();
	auto next = movers.begin();
	TrackFacts f;
	for (const UnitId unit : tracked) {
		while (next != movers.end() && next->unit < unit) out.push_back(*next++);
		if (next != movers.end() && next->unit == unit) continue;
		if (read(unit, f)) out.push_back(f);
	}
	out.insert(out.end(), next, movers.end());
}

} // namespace KT1::Core::Orders

#endif
