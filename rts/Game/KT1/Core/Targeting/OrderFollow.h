/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: which weapons follow a player's attack order (port 06-054). No engine include.
//
// While a player attack order leads the queue, every weapon that can hit the ordered target takes it. A weapon that
// cannot (its priorities refuse the target's class, or it cannot reach the target's layer, or it cannot fire at the
// ground for a ground order) does not sit idle: it keeps picking its own targets as if there were no order
// (PARITY:faf-re UnitWeapon desired-target fallback). Hold fire stops every weapon.

#ifndef KT1_CORE_TARGET_ORDER_FOLLOW_H
#define KT1_CORE_TARGET_ORDER_FOLLOW_H

namespace KT1::Core::Targeting {

enum class OrderRole { Free, Follow, Hold };

// hold: the unit holds fire; order: a player attack or manual-fire order leads; canTake: this weapon can hit its target
inline OrderRole WeaponOrderRole(bool hold, bool order, bool canTake) {
	if (hold)
		return OrderRole::Hold;
	if (!order)
		return OrderRole::Free;
	return canTake? OrderRole::Follow: OrderRole::Free;
}

// canTake for a ground-position order: the weapon must fire at surface targets and may fire into the ground
inline bool CanTakeGroundOrder(bool surface, bool noGround) { return surface && !noGround; }

}

#endif
