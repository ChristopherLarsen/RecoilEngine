/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: CargoDeathState.h, as ord_cargo_death.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/CargoDeath/CargoDeathState.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::CargoDeath {

void Cut(std::vector<std::pair<float, float>>& off) {
	float spread = 0;
	for (size_t i = 0; i < off.size(); ++i)
		for (size_t k = 0; k < i; ++k) {
			const float dx = off[i].first - off[k].first, dz = off[i].second - off[k].second;
			spread = std::max(spread, std::sqrt(dx * dx + dz * dz));
		}
	for (auto& [x, z] : off) {
		const float d = std::sqrt(x * x + z * z);
		if (!(d > spread)) continue;
		const float s = d > 0 ? spread / d : 0.0f;
		x = x * s;
		z = z * s;
	}
}

} // namespace KT1::Core::CargoDeath
