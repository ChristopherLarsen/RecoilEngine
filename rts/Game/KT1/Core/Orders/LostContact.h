/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// IN2 (pr-int-08), engine-free: does an attack order outlast the contact with its target?
// PARITY:faf-re unit/tasks/CAcquireTargetTask.cpp:446-476, CUnitAttackTargetTask.cpp:645-672,817-826: an ordered unit that can
// move keeps its order and its guns on the target and follows its true place. One that cannot move drops the order
// (CAcquireTargetTask.cpp:262-266). A target the unit took by itself on an attack-move, a patrol or a guard is an attack task on
// the same contact (CUnitPatrolTask.cpp:853-864, CUnitGuardTask.cpp:1581-1589): only the leash lets go of it (ChaseOver).

namespace KT1::Core::Orders {

// own: the unit took the target by itself; onErrand: on an attack-move, patrol or guard that goes on after it. An idle unit's own
// target is let go, and an aircraft's (the original's aircraft: not read)
constexpr bool FollowsLostContact(bool mobile, bool flies, bool own, bool onErrand) { return mobile && (!own || (onErrand && !flies)); }

// PARITY:faf-re unit/tasks/CUnitAttackTargetTask.cpp:1142-1152, 1251-1262, CAiAttackerImpl.cpp:1134-1159: the target of an
// ordered attack is gone (killed, or a false contact whose jammer is lost). The order ends at once, but a DIRECTFIRE unit with no
// next order first drives until one of its weapons reaches the last spot. It does not fire there.
constexpr bool DrivesOn(bool drives, bool directFire, bool nextOrder, bool reached) { return drives && directFire && !nextOrder && !reached; }

// a jammer's false contact as the target. held: an army of the jammer's enemies still finds the jammer; own: as above.
// PARITY:faf-re ai/CAiReconDBImpl.cpp:814, 1332-1340, sim/ReconBlip.cpp:1022-1040, ai/CAiTarget.cpp:303-326: with the jammer lost by all, dead or
// silent the contact is deleted, and the target with it. INFERENCE (no sense test on the target's path, sim/ReconBlip.cpp:978-997; not from a
// run): while it is held nothing but the leash ends the attack, radar over the contact's own place or not. An aircraft's own target: not read
constexpr bool FollowsFalse(bool held, bool mobile, bool flies, bool own) { return held && (!own || (mobile && !flies)); }

// may the unit drive on (DrivesOn): on an order, and on its own attack on a false contact (unit/tasks/CAcquireTargetTask.cpp:600-615 makes both
// the same attack). DESIGN: its own attack on a target that was killed just ends
constexpr bool MayDriveOn(bool own, bool wasFalse) { return !own || wasFalse; }

// what Command::GetKT1After says an order came from: 0 a plain order
constexpr int DRIVES_ON = -1;                                       // DESIGN: the drive to a gone target's last spot
constexpr int OnGhost(int unit) { return unit + 1; }                // the attack on what unit left behind (> 0)
constexpr int GhostOf(int after) { return after > 0 ? after - 1 : -1; }

// PARITY:faf-re CAiReconDBImpl.cpp:750-757, 681: a structure killed out of the army's sight stays on its map, and the attack on it
// goes on until the army sees the place. record: the army's memory of that unit id; x, z: the place the order was given on to
template<class Record>
constexpr bool GhostStands(const Record* record) { return record != nullptr && record->dead; }
template<class Record>
constexpr bool GhostStands(const Record* record, float x, float z) { return GhostStands(record) && record->x == x && record->z == z; }
// the record is of the unit that is gone, not of an earlier one under its id
template<class Record>
constexpr bool GhostStands(const Record* record, int def, float x, float z) { return GhostStands(record, x, z) && record->def == def; }

// is an attack on `target` the unit's own? The order it took itself is known by its tag; an aircraft's next pass at its pick is a new order
constexpr bool TookItself(int target, unsigned tag, int pickedTarget, unsigned pickedTag, bool flies) {
	return target >= 0 && target == pickedTarget && (flies || tag == pickedTag);
}
// does the own attack end with the order that finishes?
constexpr bool PickEnds(unsigned finished, unsigned pickedTag, bool flies) { return !flies && finished == pickedTag; }

} // namespace KT1::Core::Orders
