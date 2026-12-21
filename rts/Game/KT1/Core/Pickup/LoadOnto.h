/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: what a unit's load-onto order does to the transport it names (UI-GAP-024 v6 R8 and R10, ORD-007 v3 R4;
// DS-000121). No engine include.

#ifndef KT1_CORE_PICKUP_LOAD_ONTO_H
#define KT1_CORE_PICKUP_LOAD_ONTO_H

namespace KT1::Core::Pickup {

struct LoadOntoFacts {
	bool target = false;       // the order names a living unit
	bool sameTeam = false;     // of the rider's team
	bool riderFlies = false;
	bool pickupKind = false;   // the transport has pickup values (the data set may give them to only some transports)
};

// the order counts against the transport's ferry route, whichever way the unit then boards
constexpr bool TouchesFerry(const LoadOntoFacts& f) { return f.target && f.sameTeam && !f.riderFlies; }
// the pickup rule runs the boarding; else the engine's own load order does
constexpr bool TakenAsPickup(const LoadOntoFacts& f) { return TouchesFerry(f) && f.pickupKind; }

} // namespace KT1::Core::Pickup

#endif
