/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a transport joins a ferry route (port 11-079, parity with the original's guard and ferry tasks,
// faf-re CUnitGuardTask / CUnitFerryTask, read for reference). No engine include.
//
// An air transport told to guard a ferry beacon, or a transport that runs a ferry route, runs that same route: the same
// beacon, the same end and the same riders. Its own trip state starts fresh. The beacon is shared: it goes only when the
// last route on it ends.

#ifndef KT1_CORE_ORDERS_FERRY_JOIN_H
#define KT1_CORE_ORDERS_FERRY_JOIN_H

#include <cstdint>
#include <span>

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

// The joiner's route: the source's beacon, end and riders; its own trip state is new
inline void JoinRoute(FerryRoute& dst, const FerryRoute& src) {
	FerryRoute r;
	r.active = src.active;
	r.marker = src.marker;
	r.ex = src.ex;
	r.ey = src.ey;
	r.ez = src.ez;
	r.riders = src.riders;
	dst = std::move(r);
}

// Another active route than `except` (an index into `routes`, or -1) uses `marker`: the beacon stays
inline bool MarkerShared(std::span<const FerryRoute* const> routes, UnitId marker, int32_t except) {
	for (size_t i = 0; i < routes.size(); ++i) {
		if (static_cast<int32_t>(i) == except || routes[i] == nullptr) continue;
		if (routes[i]->active && routes[i]->marker == marker) return true;
	}
	return false;
}

} // namespace KT1::Core::Orders

#endif
