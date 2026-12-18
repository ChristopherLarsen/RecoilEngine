/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the energy return level, the one rule for when energy-run work comes back after the store ran empty
// (shields CMB-009 R10, intel fields ECO-003 v9 R5). No engine include.
//
// The original's brain: below 'large store' capacity, back at 'ratio' of the capacity; at or above it, back at 'amount'.

#pragma once

namespace KT1::Core::Economy {

struct EnergyReturn {
	float ratio = 0.1f;          // DESIGN shd.energy_return_ratio (original: 10 % of the store)
	float largeStore = 10000;    // DESIGN shd.energy_return_large_store (below 0: none)
	float amount = 1000;         // DESIGN shd.energy_return_amount (below 0: none)

	bool Reached(float stored, float capacity) const {
		if (largeStore >= 0 && amount >= 0 && capacity >= largeStore) return stored >= amount;
		return stored >= ratio * capacity;
	}
};

} // namespace KT1::Core::Economy
