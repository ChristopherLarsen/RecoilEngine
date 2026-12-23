/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: PickupState.h, as ord_pickup.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Pickup/PickupState.h"

#include <cmath>

namespace KT1::Core::Pickup {

Plan PointFor(float tx, float tz, const std::vector<std::pair<float, float>>& cargo, float walk) {
	float sx = 0, sz = 0;
	for (const auto& [x, z] : cargo) {
		sx = sx + x;
		sz = sz + z;
	}
	const float n = static_cast<float>(cargo.size());
	const float x = sx / n, z = sz / n, dx = x - tx, dz = z - tz;
	if (walk > 0 && std::sqrt(dx * dx + dz * dz) <= walk) return {tx, tz, WALK};
	return {x, z, cargo.size() == 1 ? STAY : WALK};
}

} // namespace KT1::Core::Pickup
