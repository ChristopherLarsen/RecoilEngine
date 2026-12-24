/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: a gun and a jammer's false contact (IN2). No engine include.
//
// PARITY:faf-re. A false contact is a target like any other contact: its jammer gives its class, layer and aim point, its own place
// gives the range. unit/core/Unit.cpp:15035-15041 and ai/CAiReconDBImpl.cpp:2073-2085: it is on the list of targets until the army
// knows that it is false. It is never "seen", so it ranks as a contact nobody has seen (TargetPick.h PickRank).

#ifndef KT1_CORE_FALSE_CONTACT_H
#define KT1_CORE_FALSE_CONTACT_H

namespace KT1::Core::Targeting {

// what an army has of a false contact now
struct FalseContact {
	bool contact = false;       // a contact it takes for real
	bool known = false;         // known to be false
	bool jammerFound = false;   // it detects the jammer, so the contact is still there for it
	bool sensed = false;        // one of its senses covers the contact's place
};

// a gun looking for a target
inline bool PicksFalse(const FalseContact& c) { return c.contact; }

// a gun that has it already. PARITY:faf-re unit/tasks/CAcquireTargetTask.cpp:494-503: nothing here asks whether it is known to be
// false; :262-267: an immobile unit lets go of a contact that no sense covers
inline bool HoldsFalse(const FalseContact& c, bool mobile) { return c.contact || (c.known && c.jammerFound && (mobile || c.sensed)); }

// a player's attack order on it. PARITY:faf-re command dispatch hands the task the contact itself (ai/IAiCommandDispatchImpl.cpp:388-392,
// unit/tasks/CUnitAttackTargetTask.cpp:662-669), so the order goes where the contact goes. It lasts as an order on a real contact does
// (Core/Orders/LostContact.h) while there is a contact at all: with the jammer lost it is gone
inline bool OrderHoldsFalse(const FalseContact& c, bool mobile) { return HoldsFalse(c, mobile) || (mobile && c.jammerFound); }

// how far a unit looks for the jammer of a false contact, elmos. PARITY:faf-re unit/core/Unit.cpp:14944: its longest weapon range,
// on guard or patrol its guard scan radius. The contact's own place must be in the gun's reach besides
inline double ScanRadius(bool guards, double guardScan, double maxRange) { return (guards && guardScan > 0.0)? guardScan: maxRange; }

// a point of the jammer, moved to its false contact. PARITY:faf-re sim/ReconBlip.cpp:911-920: a gun aims at the jammer's target point
// plus the offset, so the aim goes where the jammer goes
template<class Point, class Offset>
Point FalsePoint(Point p, const Offset& offset) {
	p[0] += offset[0];
	p[2] += offset[1];
	return p;
}

}

#endif
