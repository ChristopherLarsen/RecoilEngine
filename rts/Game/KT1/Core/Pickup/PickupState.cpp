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

std::pair<float, float> WaitPlace(float px, float pz, float fx, float fz, float right, float front, const Kind& kind) {
	if (std::sqrt(right * right + front * front) + kind.reach > kind.board) return {px, pz};   // it stops up to `reach` off its place
	// the engine's right of a front (fx, fz) is (-fz, fx)
	return {px + 2 * (fx * front - fz * right), pz + 2 * (fz * front + fx * right)};
}

std::pair<float, float> LiftPlace(float tx, float tz, const Job& job, const Member& m) {
	if (m.Travel() != WALK || !m.moving) return {tx, tz};
	return {tx + (m.mx - job.px) / 2, tz + (m.mz - job.pz) / 2};
}

float BoardDistance(float cx, float cz, float tx, float tz, const Job& job, const Member& m) {
	const auto [x, z] = LiftPlace(tx, tz, job, m);
	return std::sqrt((cx - x) * (cx - x) + (cz - z) * (cz - z));
}

} // namespace KT1::Core::Pickup
