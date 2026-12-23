/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: which weapons follow a player's attack order (port 06-054). No engine include.
//
// While a player attack order leads the queue, every weapon that can hit the ordered target takes it. A weapon that
// cannot (its priorities refuse the target's class, or it cannot reach the target's layer, or it cannot fire at the
// ground for a ground order) does not sit idle: it keeps picking its own targets as if there were no order
// (PARITY:faf-re UnitWeapon desired-target fallback). Hold fire stops every weapon.
// A ground unit's weapon follows the order only while the ordered target is within its range; on the way there it fires at
// what it picks itself (PARITY:faf-re CAcquireTargetTask, ORD-003 v3 R15). An aircraft's holds the ordered target throughout.

#ifndef KT1_CORE_TARGET_ORDER_FOLLOW_H
#define KT1_CORE_TARGET_ORDER_FOLLOW_H

#include <map>
#include <vector>

namespace KT1::Core::Targeting {

// A scripted change can arrive after this frame's callback has run. Carry
// the wake forward, ignoring obsolete schedules and duplicate entries.
inline void TakeDue(int frame, std::map<int, std::vector<int>>& due, std::vector<int>& next, std::vector<int>& out) {
	while (!due.empty() && due.begin()->first <= frame) {
		const auto& [at, ids] = *due.begin();
		for (int id: ids) {
			if (id < 0 || id >= static_cast<int>(next.size()) || next[id] < 0 || next[id] != at) continue;
			next[id] = -1;
			out.push_back(id);
		}
		due.erase(due.begin());
	}
}

// The reverse index is per owner. Keep it until its last slot lets go.
template<class Slots>
bool StillRegistered(const Slots& slots, int previous) {
	for (const auto& slot: slots) if (slot.reg == previous) return true;
	return false;
}

// An owner may have several slots registered for the same ID. A script
// can already have assigned a different ID before registration catches up.
template<class Slots>
void ForgetRegistration(Slots& slots, int removed, int nextFrame) {
	for (auto& slot : slots) {
		if (slot.reg == removed) slot.reg = -1;
		if (slot.target != removed) continue;
		slot.target = -1;
		slot.misses = 0;
		slot.noticing = false;
		slot.nextScan = nextFrame;
	}
}

// The same, each slot's next scan given by nextOf(slot) (its scheduled scan: no early wake after a kill)
template<class Slots, class NextOf>
void ForgetRegistration(Slots& slots, int removed, int nextFrame, NextOf nextOf) {
	for (auto& slot : slots) {
		if (slot.reg == removed) slot.reg = -1;
		if (slot.target != removed) continue;
		slot.target = -1;
		slot.misses = 0;
		slot.noticing = true;   // the next scan takes a target at once (TargetPick.h LoseTarget)
		slot.nextScan = nextOf(slot);
	}
	(void)nextFrame;
}

enum class OrderRole { Free, Follow, Hold };

// hold: the unit holds fire; order: a player attack or manual-fire order leads; canTake: this weapon can hit its target
inline OrderRole WeaponOrderRole(bool hold, bool order, bool canTake) {
	if (hold)
		return OrderRole::Hold;
	if (!order)
		return OrderRole::Free;
	return canTake? OrderRole::Follow: OrderRole::Free;
}

// canTake for an ordered unit: dist, rangeMin and range flat, in the same unit
inline bool OrderInReach(bool canFly, double dist, double rangeMin, double range) {
	return canFly || (dist <= range && dist > rangeMin);
}

// canTake for a ground-position order: the weapon must fire at surface targets and may fire into the ground
inline bool CanTakeGroundOrder(bool surface, bool noGround) { return surface && !noGround; }

// RR-14: the ground is asked about when a weapon picks a target (TerrainBlock.h), never before a shot: a weapon that holds a
// target or follows an order fires, and a shell whose way a hill has come into hits the hill (PARITY:faf-re UnitWeapon.cpp:3077-3200,
// CAiAttackerImpl.cpp:934). Every other bit of the weapon's avoid flags (own units, neutrals, features) stays as it was.
inline bool ShotIgnoresGround(bool follows, int target) { return follows || target >= 0; }

// the weapon's avoid flags with the ground bit set (on) or as they were before; saved: those flags, -1 while nothing was changed
inline int GroundAvoidFlags(int flags, int groundBit, bool on, int& saved) {
	if (on) {
		if ((flags & groundBit) != 0) return flags;
		saved = flags;
		return flags | groundBit;
	}
	if (saved < 0) return flags;
	const int before = saved;
	saved = -1;
	return before;
}

}

#endif
