/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a walking bomb (unit def `kamikaze`) goes off by itself (parity row SP6b). No engine include.
//
// PARITY: XRL0302_Script.lua:107-140: its trigger is on only while it attacks on an order, or is being captured or
// reclaimed; idle, driving, guarding or patrolling beside an enemy it does nothing. CFireWeaponTask.cpp:32: on hold fire
// not even an order sets it off. XRL0302_unit.bp:173-179, UnitWeapon.cpp:280-309: then the first enemy within the range,
// centre to centre on the flat, not in the air, or the point it was sent to.

#ifndef KT1_CORE_LIFECYCLE_DETONATOR_H
#define KT1_CORE_LIFECYCLE_DETONATOR_H

namespace KT1::Core::Lifecycle {

struct Detonator {
	bool ordered = false;    // the order it carries out is an attack given to it
	bool taken = false;      // it is being captured or reclaimed
	bool holdFire = false;
};

// It looks for no enemy of its own on an attack-move, a patrol or a guard, nor idle: the search reads a list that only a gun that is
// switched on fills, and its own is off (CUnitPatrolTask.cpp:486, 511; CAcquireTargetTask.cpp:396, 576). As a unit on hold fire.
inline bool TakesEnemies(bool walkingBomb, bool holdFire) { return !walkingBomb && !holdFire; }

inline bool Armed(const Detonator& d) { return (d.ordered || d.taken) && !d.holdFire; }
inline bool AtTrigger(float dx, float dz, float range) { return dx * dx + dz * dz <= range * range; }

} // namespace KT1::Core::Lifecycle

#endif
