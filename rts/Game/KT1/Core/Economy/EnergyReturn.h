/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: the energy return level, the one rule for when energy-run work comes back after the store ran empty
// (shields CMB-009 R10, intel fields ECO-003 v9 R5). No engine include.
//
// The original's brain: below 'large store' capacity, back at 'ratio' of the capacity; at or above it, back at 'amount'.

#pragma once

#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::Economy {

struct EnergyReturn {
	float ratio = 0.1f;          // DESIGN shd.energy_return_ratio (original: 10 % of the store)
	float largeStore = Eco().Energy(100000);   // PARITY (DS-000009): FAF EnergyManagerBrainComponent EnergyViable, as shd.energy_return_large_store
	float amount = Eco().Energy(10000);        // PARITY (DS-000009): 10 % of that store, as shd.energy_return_amount

	bool Reached(float stored, float capacity) const {
		if (largeStore >= 0 && amount >= 0 && capacity >= largeStore) return stored >= amount;
		return stored >= ratio * capacity;
	}
};

} // namespace KT1::Core::Economy
