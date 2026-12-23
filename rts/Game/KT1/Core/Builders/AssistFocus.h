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

// CMD-007 R9: a drone can retain its assignment after the engine drops a
// repair on a healthy host. A new player order takes priority immediately.
template<class Queue>
bool AssistsUpgrade(const Queue& orders, int32_t target, bool assigned, int guard, int move, int repair)
{
	if (orders.empty()) return assigned;
	const auto& first = orders.front();
	if (assigned && first.GetID() == repair && first.GetNumParams() == 1 && first.GetParam(0) == target) return true;
	// PARITY:faf-re CUnitRepairTask.cpp:417-433: a guard's repair of its charge turns to what the charge upgrades into
	if (orders.size() > 1 && first.GetID() == repair && first.IsInternalOrder() && first.GetNumParams() == 1 && first.GetParam(0) == target) {
		const auto& second = *(orders.begin() + 1);
		return second.GetID() == guard && second.GetNumParams() > 0 && second.GetParam(0) == target;
	}
	constexpr int LOOK = 2;   // DESIGN: guard can sit behind one internal follow move
	return ActiveGuard(orders, LOOK, guard, move) == target;
}

// PARITY:faf-re CBuildTaskHelper.cpp:314-337, IAiCommandDispatchImpl.cpp:460-477: a repair of a unit that is installing an
// upgrade works on the upgrade, whoever ordered it. `building`: what the builder works on now, so one still walking up
// lends nothing. A structure's upgrade is another matter: there a player's repair mends the hull (CUnitRepairTask.cpp:417).
template<class Queue>
bool RepairsInstall(const Queue& orders, int32_t target, int32_t building, int repair)
{
	if (orders.empty() || building != target) return false;
	const auto& first = orders.front();
	constexpr unsigned UNIT = 1, UNIT_IN_AREA = 5;   // DESIGN: the two forms of a repair of one unit
	return first.GetID() == repair && (first.GetNumParams() == UNIT || first.GetNumParams() == UNIT_IN_AREA)
		&& first.GetParam(0) == target;
}

// what a guard of a whole unit with a damaged shield is doing now
struct ShieldGuard {
	bool guards = false;         // the guard order is the active one
	bool builds = false;         // it has a site or a repair of its own
	bool paused = false;
	bool upgrading = false;      // the charge is a structure in its upgrade
	bool helpsInstall = false;   // its rate goes into the charge's running install
};

// PARITY:faf-re CBuildTaskHelper.cpp:314-337: one rate; an install takes all of it and returns before the shield (:351-394)
inline bool TopsUpShield(const ShieldGuard& g) {
	return g.guards && !g.builds && !g.paused && !g.upgrading && !g.helpsInstall;
}

} // namespace KT1::Core::Builders
