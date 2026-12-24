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

// MO10: what a load-onto order at the front of the rider's queue does. The pickup rule moves the rider, so the order only stands there
// until the rider is aboard, with the orders after it; one whose load has ended ends too (PARITY:faf-re unit/tasks/CUnitCallTransport.cpp:217-219)
enum class OntoFront {
	Engine,   // not the rule's: the engine's own order runs (also for a rider that is aboard: it ends there)
	Stand,    // it waits where it is: for the other riders of its command, or for the transport to come
	Leave,    // it walks to its place or is lifted: nothing to do
	End,
};
struct OntoFrontFacts {
	bool pickup = false;    // TakenAsPickup
	bool aboard = false;    // of this transport
	bool listed = false;    // in its load
	bool stands = false;    // waits for its command's turn, or stays for the transport to fetch it
};
constexpr OntoFront AtFront(const OntoFrontFacts& f) {
	if (!f.pickup || f.aboard) return OntoFront::Engine;
	if (!f.listed) return OntoFront::End;
	return f.stands ? OntoFront::Stand : OntoFront::Leave;
}

} // namespace KT1::Core::Pickup

#endif
