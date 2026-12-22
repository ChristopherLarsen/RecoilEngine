/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// KT1 Orders core, engine-free (DS-000083): how close an attacker must come to a target. Parity (faf-re, read for reference):
// the attack task closes in by the weapon that can take the target on its layer now, not by the unit's longest weapon.

#include <algorithm>

namespace KT1::Core::Orders {

// the longest range over the weapons that can take the target; `fallback` (the unit's longest) while none can
template<class Weapons, class CanTake, class Range>
float ReachFor(const Weapons& weapons, float fallback, CanTake&& canTake, Range&& range) {
	float reach = 0.0f;
	for (const auto& w : weapons) {
		if (canTake(w)) reach = std::max(reach, static_cast<float>(range(w)));
	}
	return reach > 0.0f ? reach : fallback;
}

// how near an attack order brings the unit: a manual-fire weapon (the commander's special shot) does not count, unless the order
// is its own. PARITY: the original leaves ManualFire weapons out of the attack range (CAiAttackerImpl::GetMaxWeaponRange), CMB-004 v6 K
template<class Weapons, class IsManual, class Range>
float AttackReach(const Weapons& weapons, float longest, bool manualOrder, IsManual&& isManual, Range&& range) {
	if (manualOrder) return longest;
	return ReachFor(weapons, longest, [&](const auto& w) { return !isManual(w); }, range);
}

} // namespace KT1::Core::Orders
