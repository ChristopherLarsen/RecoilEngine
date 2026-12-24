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

namespace {
// the engine's right of a front (x, z) is (-z, x)
std::pair<float, float> Off(float x, float z, Facing f, const Member& m, float times) {
	return {x + times * (f.x * m.front - f.z * m.right), z + times * (f.z * m.front + f.x * m.right)};
}
}

void SetAttach(Member& m, float right, float front, const Kind& kind) {
	const bool tooFar = std::sqrt(right * right + front * front) + kind.reach > kind.board;   // it stops up to `reach` off its place
	m.right = tooFar ? 0 : right;
	m.front = tooFar ? 0 : front;
}

Facing PickupFacing(float tx, float tz, float px, float pz, Facing own) {
	const float dx = px - tx, dz = pz - tz, n = std::sqrt(dx * dx + dz * dz);
	return n > 0.01f ? Facing{dx / n, dz / n} : own;   // DESIGN: nearer than this it has no direction
}

std::pair<float, float> WaitPlace(float px, float pz, Facing pickup, const Member& m, bool onePoint) {
	return Off(px, pz, pickup, m, onePoint ? 0.0f : 2.0f);
}

std::pair<float, float> LiftPlace(float tx, float tz, Facing own, const Member& m) {
	return Off(tx, tz, own, m, m.Travel() == WALK ? 1.0f : 0.0f);
}

float BoardDistance(float cx, float cz, float tx, float tz, Facing own, const Member& m) {
	const auto [x, z] = m.Boarding() ? std::pair(tx, tz) : LiftPlace(tx, tz, own, m);
	const float d = std::sqrt((cx - x) * (cx - x) + (cz - z) * (cz - z));
	return m.Boarding() && m.Travel() == WALK ? std::fabs(d - std::sqrt(m.right * m.right + m.front * m.front)) : d;
}

} // namespace KT1::Core::Pickup
