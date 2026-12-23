/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: the original's PrefersPrimaryWeaponTarget (CAcquireTargetTask). A weapon with the flag that is not the
// unit's primary (weapon 1) takes the primary's target whenever the primary has one and this weapon has a firing solution
// for it; otherwise it picks its own target as usual. customParams.prefers_primary. No engine include.

#ifndef KT1_CORE_TARGETING_PREFER_PRIMARY_H
#define KT1_CORE_TARGETING_PREFER_PRIMARY_H

namespace KT1::Core::Targeting {

// flag: the weapon prefers the primary's target; isPrimary: it is weapon 1; primaryHasTarget: weapon 1 has a unit target;
// solution: this weapon could fire at that target now (range and aim)
inline bool TakePrimaryTarget(bool flag, bool isPrimary, bool primaryHasTarget, bool solution) {
	return flag && !isPrimary && primaryHasTarget && solution;
}

// The original's StopOnPrimaryWeaponBusy (CAcquireTargetTask.cpp:402-412): the bombs of a fighter-bomber have no target of their own
// while weapon 1 has a unit it may attack. customParams.waits_for_primary. primaryCanAttack: by layer and category, not by reach or
// a clear shot
inline bool WaitsForPrimary(bool flag, bool isPrimary, bool primaryHasTarget, bool primaryCanAttack) {
	return flag && !isPrimary && primaryHasTarget && primaryCanAttack;
}

} // namespace KT1::Core::Targeting

#endif
