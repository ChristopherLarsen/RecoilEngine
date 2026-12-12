/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: where a queued patrol point goes while the unit patrols (11-024, parity with the original's command
// queue, faf-re CUnitCommandQueue, read for reference). No engine include.
//
// A patrol loop rotates its points, so the queue's end is not the loop's end. A new point goes in front of the oldest
// entry (the lowest tag: the engine keeps a patrol point's tag when the loop rotates it), so it joins the loop as its
// last point. The oldest entry in front, or no patrol running: the point is appended as usual.

#ifndef KT1_CORE_ORDERS_PATROL_INSERT_H
#define KT1_CORE_ORDERS_PATROL_INSERT_H

#include <cstdint>
#include <span>

namespace KT1::Core::Orders {

// tags: the queue front first. Returns the index to insert at, or -1 to append.
inline int32_t PatrolInsertIndex(std::span<const uint32_t> tags, bool patrolling) {
	if (!patrolling || tags.size() < 2) return -1;
	size_t oldest = 0;
	for (size_t i = 1; i < tags.size(); ++i)
		if (tags[i] < tags[oldest]) oldest = i;
	return oldest > 0 ? static_cast<int32_t>(oldest) : -1;
}

} // namespace KT1::Core::Orders

#endif
