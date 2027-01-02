/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// KT1 Orders core, engine-free (DS-000083): how close an attacker must come to a target. Parity (faf-re, read for reference):
// the attack task closes in by the weapon that can take the target on its layer now, not by the unit's longest weapon.

namespace KT1::Core::Orders {

// N45: the weapon that sets where an attack order stops: the first in the unit's order that can take the target, not the longest.
// PARITY:faf-re ai/CAiAttackerImpl.cpp:1022-1040, 1173, unit/tasks/CUnitAttackTargetTask.cpp:1263-1267. `counts`: the weapon can take
// the target and is no manual-fire one (CMB-004 v6 K) nor one that is left out while off (LeftOut). -1: none
template<class Weapons, class Counts>
int AttackWeapon(const Weapons& weapons, Counts&& counts) {
	int i = 0;
	for (const auto& w : weapons) {
		if (counts(w)) return i;
		++i;
	}
	return -1;
}
// The same for a ship that dives: the first whose targets hold on the ship's layer now (`here`), so that a dived one closes in to its
// torpedo's reach and not to its deck gun's. None: the first at the surface, where such an order brings it (AutoSurface)
template<class Weapons, class Counts, class Here>
int AttackWeapon(const Weapons& weapons, Counts&& counts, Here&& here) {
	const int now = AttackWeapon(weapons, [&](const auto& w) { return counts(w) && here(w); });
	return now >= 0 ? now : AttackWeapon(weapons, counts);
}

// PARITY:faf-re unit/core/UnitWeapon.cpp:3290: a switched-off weapon still counts, unless its blueprint has IgnoreIfDisabled. Of the
// mobile units' guns only the two of XSL0305 have it (XSL0305_unit.bp:229,301), which are ours with a mode; its first weapon, a dummy,
// has the reach of the gun in use once the mode was set (StopReach), so leaving the other gun out is the same.
// diving: a commander under water with torpedoes. The original gives its first, dummy weapon their reach (URL0001_script.lua:575-583),
// which ours has not: there the weapons in use count, the longest first
constexpr bool LeftOut(bool off, bool modeOn, bool diving) { return !modeOn || (diving && off); }

// The reach the attack closes to, with the original's dummy weapon first in its order (dummy; 0: none).
// PARITY: UAL0104_unit.bp:151 and the other mobile anti-air's never change; XSL0305's (XSL0305_unit.bp:204) is resized to the gun in use
// by SetSniperMode alone (xsl0305_script.lua:57-72, 120-151), so a unit that never changed its mode keeps the shorter one
constexpr float StopReach(float gun, float dummy, bool modeWasSet) { return dummy > 0 && dummy < gun && !modeWasSet ? dummy : gun; }

// Whether an attacker stands and fires: once the weapon that sets the stop has the target; one that may not move, or with no such
// weapon, once any has it
constexpr bool StopsToFire(bool setterHas, bool anyHas, bool setterKnown, bool mayMove) { return setterHas || (anyHas && (!setterKnown || !mayMove)); }

} // namespace KT1::Core::Orders
