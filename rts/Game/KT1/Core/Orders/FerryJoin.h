/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a transport joins a ferry route (port 11-079, parity with the original's guard and ferry tasks,
// faf-re CUnitGuardTask / CUnitFerryTask, read for reference). No engine include.
//
// An air transport told to guard a ferry beacon, or a transport that runs a ferry route, runs that same route: the same
// beacon, the same end and the same riders. Its own trip state starts fresh. The beacon is shared: it goes only when the
// last route on it ends.

#ifndef KT1_CORE_ORDERS_FERRY_JOIN_H
#define KT1_CORE_ORDERS_FERRY_JOIN_H

#include <algorithm>
#include <cstdint>
#include <utility>

#include "Game/KT1/Core/Orders/OrdersState.h"

namespace KT1::Core::Orders {

enum class FerryJoin : uint8_t { None, Marker, Transport };

struct FerryJoinFacts {
	bool airTransport = false;     // the guard's giver: an air transport (a transport kind that flies)
	bool sameTeam = false;         // the guarded unit is on its team
	bool targetMarker = false;     // the guarded unit is the beacon of an active route
	bool targetFerrying = false;   // the guarded unit is a transport with an active route
	bool self = false;             // it guards itself
};

// PARITY:faf-re CUnitGuardTask: a guard of a beacon or of a ferrying transport joins that ferry; anything else is a guard
inline FerryJoin FerryJoinOf(const FerryJoinFacts& f) {
	if (!f.airTransport || !f.sameTeam || f.self) return FerryJoin::None;
	if (f.targetMarker) return FerryJoin::Marker;
	if (f.targetFerrying) return FerryJoin::Transport;
	return FerryJoin::None;
}

// 11-047: a shifted trip remains queued while the rider completes earlier player orders.
// An internal steering step belongs to its parent and does not block the active guard.
enum class FerryGuard { Missing, Queued, Active };
template<class Queue, class IsGuard, class IsInternal>
FerryGuard FindFerryGuard(const Queue& queue, IsGuard matches, IsInternal internal) {
	bool queued = false;
	for (const auto& order : queue) {
		if (matches(order)) return queued ? FerryGuard::Queued : FerryGuard::Active;
		if (!internal(order)) queued = true;
	}
	return FerryGuard::Missing;
}

// The joiner's route: the source's beacon, end and riders; its own trip state is new
inline void JoinRoute(FerryRoute& dst, const FerryRoute& src) {
	FerryRoute r;
	r.active = src.active;
	r.marker = src.marker;
	r.ex = src.ex;
	r.ey = src.ey;
	r.ez = src.ez;
	r.via = src.via;
	r.riders = src.riders;
	dst = std::move(r);
}

// 13-031: one beacon has one destination. Editing it preserves each transport's own trip and arrival order.
// A plain order is a new route from the same beacon: its via points go (PARITY:faf-re, a new ferry order replaces the
// route). `addPoint` (a shifted order): the old end becomes the last via point and the new point the end
// (PARITY:faf-re CUnitFerryTask, the route is the queue of ferry orders; the last one is the set-down).
inline void SetFerryDestination(State& state, UnitId marker, float x, float y, float z, bool addPoint = false) {
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (slot == DenseIndex::NONE) continue;
		FerryRoute& r = state.ferry[slot];
		if (!r.active || r.marker != marker) continue;
		if (!addPoint) r.via.clear();
		else if (r.via.size() < FERRY_MOST_VIA) r.via.push_back(FerryPoint{r.ex, r.ey, r.ez});
		r.ex = x;
		r.ey = y;
		r.ez = z;
	}
}

// 13-030: after a departure the beacon points to a surviving transport, lowest id first.
inline UnitId FirstFerry(const State& state, UnitId marker) {
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (slot != DenseIndex::NONE && state.ferry[slot].active && state.ferry[slot].marker == marker) return t;
	}
	return NO_UNIT;
}

// A rider that has left the route cannot be picked up or stopped by the old trip again. Retire a lost
// marker's routes before its id can be reused. The transport's own route is ended separately by EndFerry.
inline void ForgetFerryUnit(State& state, UnitId unit) {
	std::vector<UnitId> ended;
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (slot == DenseIndex::NONE) continue;
		FerryRoute& route = state.ferry[slot];
		if (route.marker == unit) {
			route = FerryRoute{};
			ended.push_back(t);
			continue;
		}
		std::erase(route.riders, unit);
		std::erase(route.waiting, unit);
		std::erase(route.trip, unit);
		std::erase_if(route.arrived, [unit](const FerryArrival& arrival) { return arrival.unit == unit; });
	}
	for (const UnitId t : ended) state.ferryUnits.Erase(t);
}

} // namespace KT1::Core::Orders

#endif
