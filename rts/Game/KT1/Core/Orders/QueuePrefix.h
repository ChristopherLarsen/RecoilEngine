/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <cstdint>

namespace KT1::Core::Orders {
// The walk only consumes the bounded prefix. Preserve the actual queue
// length, including the portion not used for front classification.
template<class Unit, class Queue, class Convert>
void ReadPrefix(Unit& out, const Queue& queue, Convert convert) {
	out.queueLen = static_cast<int32_t>(queue.size());
	out.numQueue = 0;
	out.queue = {};
	for (const auto& command : queue) {
		if (out.numQueue == out.queue.size()) break;
		out.queue[out.numQueue++] = convert(command);
	}
}

// For a record just reset: the prefix, or the front entry alone when `frontIsEnough(front)`. queueLen is always the
// whole queue's. True: only the front was needed.
template<class Unit, class Queue, class Convert, class FrontIsEnough>
bool ReadFrontOrPrefix(Unit& out, const Queue& queue, Convert convert, FrontIsEnough frontIsEnough) {
	out.queueLen = static_cast<int32_t>(queue.size());
	for (const auto& command : queue) {
		if (out.numQueue == out.queue.size()) break;
		out.queue[out.numQueue++] = convert(command);
		if (out.numQueue == 1 && frontIsEnough(out.queue[0])) return true;
	}
	return false;
}
}
