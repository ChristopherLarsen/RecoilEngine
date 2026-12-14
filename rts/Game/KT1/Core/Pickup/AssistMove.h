/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup core: a move given to transports and land units together (port 11-101, ORD-007 R5; parity with the
// original's assisted move, faf-re AssistMove / CallTransport, read for reference). No engine include.
//
// The transports in the order carry the land units in it: each land unit goes to the first transport (ascending id) that
// fits it and has room left, and that transport unloads them all at the goal. A land unit no transport takes walks there.

#ifndef KT1_CORE_PICKUP_ASSIST_MOVE_H
#define KT1_CORE_PICKUP_ASSIST_MOVE_H

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace KT1::Core::Pickup {

// Q-PORT11D-B: the unload goal is one nav cell round the goal (PARITY:faf-re CUnitAssistMoveTask::Start, a one-cell
// unload rect; 1 MU = 8 elmos, REQ OUT-0001), elmos. It is also the engine's least unload radius (SQUARE_SIZE)
constexpr float ASSIST_UNLOAD_RADIUS = 8.0f;

struct AssistCarrier { int32_t id = 0; int32_t room = 0; };   // room: cargo it can still take (DESIGN: one per land unit)

// pairs (transport, cargo), cargo ascending. fits(t, c): the transport's kind can take that unit.
template<class Fits>
std::vector<std::pair<int32_t, int32_t>> PairAssist(std::vector<AssistCarrier> carriers, std::vector<int32_t> land, Fits fits) {
	std::sort(carriers.begin(), carriers.end(), [](const AssistCarrier& a, const AssistCarrier& b) { return a.id < b.id; });
	std::sort(land.begin(), land.end());
	land.erase(std::unique(land.begin(), land.end()), land.end());
	std::vector<std::pair<int32_t, int32_t>> out;
	for (const int32_t c : land) {
		for (AssistCarrier& t : carriers) {
			if (t.room <= 0 || !fits(t.id, c)) continue;
			--t.room;
			out.emplace_back(t.id, c);
			break;
		}
	}
	return out;
}

} // namespace KT1::Core::Pickup

#endif
