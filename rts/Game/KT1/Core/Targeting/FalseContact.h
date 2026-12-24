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
// :722-729 for a manual-fire order, unit/tasks/CUnitAttackTargetTask.cpp:662-669), so the order goes where the contact goes. It lasts as
// long as the contact is there at all, known to be false or not, on radar or not, for a fixed unit as for a mobile one: until no enemy
// army of the jammer finds the jammer (ai/CAiReconDBImpl.cpp:793-815, 1277-1306), or it stops jamming. Then it ends at once.
// foes: the armies the jammer hides from; finds(army): it detects the jammer
template<class Armies, class Finds>
bool OrderHoldsFalse(const Armies& foes, Finds finds) {
	for (const auto& army : foes) if (finds(army)) return true;
	return false;
}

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

// the contact in this step: where its jammer is, moved by the offset, and as fast as the jammer. PARITY:faf-re ai/CAimManipulator.cpp:1014-1018,
// entity/Entity.cpp:2723-2730: a gun leads it by its own movement, which is the jammer's, as the offset stays
template<class Point>
struct FalseMotion { Point at, speed; };
template<class Point, class Offset>
FalseMotion<Point> FalseMoves(const Point& jammer, const Point& jammerSpeed, const Offset& offset) { return {FalsePoint(jammer, offset), jammerSpeed}; }

}

#endif
