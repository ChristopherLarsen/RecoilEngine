/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a transport joins a ferry route (port 11-079, parity with the original's guard and ferry tasks,
// faf-re CUnitGuardTask / CUnitFerryTask, read for reference). No engine include.
//
// An air transport told to guard a ferry beacon, or a transport that runs a ferry route, runs that same route: the same
// beacon, the same end and the same riders. Its own trip state starts fresh. The beacon is the first transport's: it goes
// with that one's order, and the helpers' routes with it (PARITY:faf-re unit/CUnitCommand.cpp:1539-1541, CUnitFerryTask.cpp:946-969).

#ifndef KT1_CORE_ORDERS_FERRY_JOIN_H
#define KT1_CORE_ORDERS_FERRY_JOIN_H

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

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

// Whether an order to a transport on a ferry route ends the route: every order that takes the transport elsewhere, with Shift too, as a
// move always did. Not one that loads it (a rider's pickup, UI-GAP-024 v4 R7), not a switch or a pause, not a step a rule puts in
// front of its orders, and not a guard that joins a ferry (JoinFerry leaves the old route itself, and keeps the one it is on).
// canAttack: it has a gun; an attack given to one without is refused later, so its route stays.
inline bool EndsFerryRoute(CommandKind kind, bool internal, FerryJoin join, bool canAttack) {
	switch (kind) {
		case CommandKind::Stop: case CommandKind::Move: return true;
		case CommandKind::Guard: return !internal && join == FerryJoin::None;
		case CommandKind::Attack: case CommandKind::AreaAttack: case CommandKind::ManualFire: return !internal && canAttack;
		case CommandKind::Patrol: case CommandKind::Fight: case CommandKind::AMove: case CommandKind::GuardGround:
		case CommandKind::Repair: case CommandKind::Reclaim: case CommandKind::Capture: case CommandKind::Resurrect:
		case CommandKind::LoadOnto: case CommandKind::UnloadUnit: case CommandKind::UnloadUnits: return !internal;
		default: return false;
	}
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
	r.single = src.single;
	r.riders = src.riders;
	r.helper = true;
	dst = std::move(r);
}

// UI-GAP-024 v6 R8 (PARITY:faf-re CUnitCallTransport.cpp:202-213: the unit stands until the command is the front one of its transport too):
// a load with Shift onto a ferrying transport. joined: the units this same command has sent aboard before `unit`
inline void HoldFerryLoad(FerryRoute& r, UnitId unit, std::span<const UnitId> joined) {
	std::erase_if(r.held, [unit](const FerryHeld& h) { return h.unit == unit; });   // it had another order since
	const auto same = std::ranges::find_if(r.held, [&](const FerryHeld& h) { return std::ranges::find(joined, h.unit) != joined.end(); });
	const int32_t load = same != r.held.end() ? same->load : r.held.empty() ? 1 : r.held.back().load + 1;
	r.held.push_back({unit, load});
}
inline bool HoldsFerryLoad(const FerryRoute& r, UnitId unit) {
	return r.active && std::ranges::find(r.held, unit, &FerryHeld::unit) != r.held.end();
}

// 13-031: one beacon has one destination. Editing it preserves each transport's own trip and arrival order.
// extend: a further ferry order: the old end becomes a route point (UI-GAP-024 v3 R5); on a route of the beacon alone there was none
inline void SetFerryDestination(State& state, UnitId marker, float x, float y, float z, bool extend = false) {
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (slot == DenseIndex::NONE) continue;
		FerryRoute& r = state.ferry[slot];
		if (!r.active || r.marker != marker) continue;
		if (extend && !r.single) r.via.insert(r.via.end(), {r.ex, r.ey, r.ez});
		r.ex = x;
		r.ey = y;
		r.ez = z;
		r.single = false;
	}
}

// A further ferry order while the transport flies out with riders (PARITY:faf-re CUnitFerryTask, read for reference): the
// trip goes on. Already on its drop leg it still drops there; before that it flies the points it has left, then the old
// end, then drops at the new end. moves: the route points still queued; drop: where the queued unload goes; end: the
// route's new end; each point is x, y, z. change is false when the queued orders already are right.
struct FerryTripEdit {
	bool change = false;
	std::vector<float> points;   // the points to fly before the drop at the new end
};
inline FerryTripEdit EditFerryTrip(bool onTrip, bool dropping, std::span<const float> moves, std::span<const float> drop, std::span<const float> end) {
	constexpr size_t POINT = 3;   // DESIGN (engine fact): x, y, z
	FerryTripEdit edit;
	if (!onTrip || dropping || drop.size() < POINT || end.size() < POINT) return edit;
	if (drop[0] == end[0] && drop[2] == end[2]) return edit;   // the same end again
	edit.change = true;
	edit.points.assign(moves.begin(), moves.end());
	edit.points.insert(edit.points.end(), drop.begin(), drop.begin() + POINT);
	return edit;
}

// 13-030: after a departure the beacon points to a surviving transport, lowest id first.
inline UnitId FirstFerry(const State& state, UnitId marker) {
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (slot != DenseIndex::NONE && state.ferry[slot].active && state.ferry[slot].marker == marker) return t;
	}
	return NO_UNIT;
}

// MO11: the transports whose routes end because the route of `ended` did, lowest id first. A helper takes nobody with it. Ask while
// `ended`'s route is still there.
inline std::vector<UnitId> HelpersEnded(const State& state, UnitId ended) {
	std::vector<UnitId> out;
	const auto own = state.SlotOf(ended);
	if (own == DenseIndex::NONE || !state.ferry[own].active || state.ferry[own].helper) return out;
	for (const UnitId t : state.ferryUnits.Ids()) {
		const auto slot = state.SlotOf(t);
		if (t == ended || slot == DenseIndex::NONE) continue;
		const FerryRoute& r = state.ferry[slot];
		if (r.active && r.helper && r.marker == state.ferry[own].marker) out.push_back(t);
	}
	return out;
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
		std::erase_if(route.held, [unit](const FerryHeld& h) { return h.unit == unit; });
		std::erase_if(route.arrived, [unit](const FerryArrival& arrival) { return arrival.unit == unit; });
	}
	for (const UnitId t : ended) state.ferryUnits.Erase(t);
	std::erase_if(state.ferrySpots, [unit](const FerrySpot& k) { return k.unit == unit || k.marker == unit; });
	std::erase_if(state.ferryMoves, [unit](const FerryMove& k) { return k.marker == unit; });
}

// MO11 (PARITY:faf-re CUnitWaitForFerryTask.cpp:264-268, the rider's order ends when it is down and its next one runs; the
// ferry and the unload give a rider no order): what a rider had queued behind its boarding, kept while it is carried.
inline void KeepRiderOrders(State& state, UnitId unit, UnitId transport, std::vector<LaterOrder> orders) {
	std::erase_if(state.riderOrders, [unit](const RiderOrders& r) { return r.unit == unit; });
	if (!orders.empty()) state.riderOrders.push_back({unit, transport, false, std::move(orders)});
}

// ordered with Shift once its transport collects it: behind what is kept already. The unit's queue is the pickup's by then, and each unit
// that joins the load has its walk given anew (L21980: a rider's own move was gone after one step)
inline void AddRiderOrder(State& state, UnitId unit, UnitId transport, LaterOrder order) {
	const auto it = std::find_if(state.riderOrders.begin(), state.riderOrders.end(), [&](const RiderOrders& r) { return r.unit == unit && r.transport == transport && !r.down; });
	if (it != state.riderOrders.end()) { it->orders.push_back(std::move(order)); return; }
	std::vector<LaterOrder> first;
	first.push_back(std::move(order));
	KeepRiderOrders(state, unit, transport, std::move(first));
}

// set down by its transport: due, with what was queued for it since behind the kept orders
inline void RiderSetDown(State& state, UnitId unit, UnitId transport, std::vector<LaterOrder> since) {
	const auto it = std::find_if(state.riderOrders.begin(), state.riderOrders.end(), [&](const RiderOrders& r) { return r.unit == unit && r.transport == transport; });
	if (it == state.riderOrders.end()) {
		KeepRiderOrders(state, unit, transport, std::move(since));
		if (!state.riderOrders.empty() && state.riderOrders.back().unit == unit) state.riderOrders.back().down = true;
		return;
	}
	it->down = true;
	it->orders.insert(it->orders.end(), std::make_move_iterator(since.begin()), std::make_move_iterator(since.end()));
}

// the riders whose orders are due now; `aboard(rider, transport)`: still on its way with that transport. One that is neither
// down nor on its way has been ordered elsewhere: its kept orders are dropped.
template<class Aboard, class Carried>
std::vector<RiderOrders> TakeRiderOrders(State& state, Aboard aboard, Carried carried) {
	std::vector<RiderOrders> due, kept;
	for (RiderOrders& r : state.riderOrders) {
		if (r.down && !carried(r.unit)) due.push_back(std::move(r));
		else if (r.down || aboard(r.unit, r.transport)) kept.push_back(std::move(r));
	}
	state.riderOrders = std::move(kept);
	return due;
}

} // namespace KT1::Core::Orders

#endif
