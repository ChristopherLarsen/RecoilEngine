/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Guard admission, DS-000061. No engine include.

#pragma once

namespace KT1::Core::Orders {

// Parity: the original refuses a Guard aimed at the issuing unit itself, and a Guard on a unit that already
// guards the issuer, before any queue change (faf-re Sim.cpp ProcessIssuedUnitCommand). The target's guarded
// unit is its first non-internal order when that order is a Guard. guardOf returns the guarded id or -1.
template<class Queue, class Internal, class GuardOf>
bool GuardAdmits(int issuer, int target, const Queue& targetQueue, Internal internal, GuardOf guardOf) {
	if (target == issuer) return false;
	for (const auto& order : targetQueue) {
		if (internal(order)) continue;
		return guardOf(order) != issuer;
	}
	return true;
}

} // namespace KT1::Core::Orders
