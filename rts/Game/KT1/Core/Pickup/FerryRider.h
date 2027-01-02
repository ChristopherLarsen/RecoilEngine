/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup core: a unit that waits by its factory for the transport that guards it. No engine include.
//
// PARITY:faf-re CUnitFerryTask.cpp:717-800, CUnitWaitForFerryTask.cpp:212, 244-266, read for reference: the unit is not given
// the moves its factory's rally begins with; the transport flies those, to the last one. Until it is set down the unit runs
// none of the rest. A transport lost before it called the unit leaves it waiting; one lost after that ends the wait, and the
// unit runs the rest, never the skipped moves.
// The rest is kept here and not in the unit's queue: the walk to a landed transport, and the engine's set-down, clear a queue.

#ifndef KT1_CORE_PICKUP_FERRY_RIDER_H
#define KT1_CORE_PICKUP_FERRY_RIDER_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Rally/RallyState.h"

namespace KT1::Core::Pickup {

// an order its owner added with Shift: the wait is the order the unit runs, so it stands behind the wait and behind the rest
struct AddedOrder {
	int32_t cmd = 0, options = 0;
	std::vector<float> params;
	template<class A> void Walk(A& a) { a(cmd, options, params); }
};

struct FerryRider {   // by unit; saved
	int32_t factory = -1;
	bool called = false, aboard = false;
	bool hasGoal = false;                 // gx, gz: the last of the skipped moves
	float gx = 0, gz = 0;
	std::vector<Rally::KeptOrder> rest;   // its orders once it is down
	std::vector<AddedOrder> added;        // then these
	template<class A> void Walk(A& a) { a(factory, called, aboard, hasGoal, gx, gz, rest, added); }

	// where its transport sets it down: the last skipped move, else the last point of the rest
	bool Goal(float& x, float& z) const {
		if (hasGoal) { x = gx; z = gz; return true; }
		for (std::size_t i = rest.size(); i-- > 0;) {
			if (!rest[i].point) continue;
			x = rest[i].x;
			z = rest[i].z;
			return true;
		}
		return false;
	}
};

inline FerryRider MakeFerryRider(int32_t factory, const std::vector<Rally::KeptOrder>& rally, int32_t moveCmd) {
	FerryRider r;
	r.factory = factory;
	std::size_t n = 0;
	while (n < rally.size() && rally[n].cmd == moveCmd && rally[n].point) ++n;
	if (n > 0) { r.hasGoal = true; r.gx = rally[n - 1].x; r.gz = rally[n - 1].z; }
	r.rest.assign(rally.begin() + static_cast<std::ptrdiff_t>(n), rally.end());
	return r;
}

struct RiderFacts {
	bool carried = false;   // on a transport now
	bool loading = false;   // a transport still means to pick it up
	bool factory = false;   // its factory stands and is its owner's
	bool walking = false;   // it still leaves the pad, or runs an order
};
// Looked at once a step. true: its wait is over and it runs the rest
inline bool RiderReleased(FerryRider& r, const RiderFacts& f) {
	if (f.carried) { r.aboard = true; return false; }
	if (r.aboard) return true;                  // set down
	// the transport died or gave the pickup up; or, before the call, the factory died or changed hands (CUnitWaitForFerryTask.cpp:
	// 212-213, Sim.cpp:8175: a transfer destroys the old factory). Either way a walk under way is finished first
	const bool over = r.called ? !f.loading : !f.factory;
	return over && !f.walking;
}

// an order of its owner's that replaces its orders ends the wait and what was kept. The orders of the exit do not, nor the
// stop the engine gives a unit as it is loaded or set down
inline bool EndsWait(const FerryRider& r, bool carried, bool exitOrder, bool replaces) {
	return replaces && !exitOrder && !r.aboard && !carried;
}

// MO11: who has a place aboard before `rider`, in order: those whose pickup is under way, then those already standing at the
// beacon, then the rider. PARITY:faf-re CUnitFerryTask.cpp:400-472, 584-592: a ferry takes all who wait for it at once, so one
// that came later never boards ahead of one the transport has yet to call.
inline std::vector<int32_t> BoardingOrder(const std::vector<int32_t>& pending, const std::vector<int32_t>& standing, int32_t rider) {
	std::vector<int32_t> order;
	const auto add = [&](int32_t u) {
		if (u != rider && std::find(order.begin(), order.end(), u) == order.end()) order.push_back(u);
	};
	for (const int32_t u : pending) add(u);
	for (const int32_t u : standing) add(u);
	order.push_back(rider);
	return order;
}

// Whether one that stands at the beacon goes aboard on this trip (`taken`: who fits, in BoardingOrder) and is not called yet: the
// rider then stands with it, and the route calls them together at its next look. Sent straight aboard it would start the load, and
// those standing would not be called until that load had ended (FERRY-E1 at 10 steps a second: the first two stayed behind).
inline bool StandsWithEarlier(const std::vector<int32_t>& standing, const std::vector<int32_t>& pending, const std::vector<int32_t>& taken, int32_t rider) {
	const auto in = [](const std::vector<int32_t>& list, int32_t u) { return std::find(list.begin(), list.end(), u) != list.end(); };
	return std::any_of(standing.begin(), standing.end(), [&](int32_t u) { return u != rider && !in(pending, u) && in(taken, u); });
}

using FerryRiders = std::map<int32_t, FerryRider>;
// an order with Shift to a unit that waits or rides. true: kept. The exit's own orders are not
inline bool AddBehindWait(FerryRiders& riders, int32_t unit, bool exitOrder, AddedOrder order) {
	const auto it = riders.find(unit);
	if (it == riders.end() || exitOrder) return false;
	it->second.added.push_back(std::move(order));
	return true;
}
inline bool NamesUnit(const Rally::KeptOrder& o, int32_t unit) { return !o.point && o.target == unit; }
inline bool NamesUnit(const AddedOrder& o, int32_t unit) { return o.params.size() == 1 && static_cast<int32_t>(o.params[0]) == unit; }
// a dead unit's id can be used again: no kept order may still name it
inline void ForgetFerryTarget(FerryRiders& riders, int32_t unit) {
	for (auto& [id, r] : riders) {
		std::erase_if(r.rest, [unit](const Rally::KeptOrder& o) { return NamesUnit(o, unit); });
		std::erase_if(r.added, [unit](const AddedOrder& o) { return NamesUnit(o, unit); });
	}
}
// it waits by that unit, or one of its kept orders names it
inline bool NamesUnit(const FerryRider& r, int32_t unit) {
	const auto names = [unit](const auto& o) { return NamesUnit(o, unit); };
	return r.factory == unit || std::any_of(r.rest.begin(), r.rest.end(), names) || std::any_of(r.added.begin(), r.added.end(), names);
}
inline void RenameUnit(FerryRider& r, int32_t old, int32_t made) {
	if (r.factory == old) r.factory = made;
	for (Rally::KeptOrder& o : r.rest) if (NamesUnit(o, old)) o.target = made;
	for (AddedOrder& o : r.added) if (NamesUnit(o, old)) o.params[0] = static_cast<float>(made);
}

} // namespace KT1::Core::Pickup

#endif
