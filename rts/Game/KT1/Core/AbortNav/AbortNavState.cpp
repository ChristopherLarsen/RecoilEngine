/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: AbortNavState.h, as the SupCom abort-navigation functions have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/Core/Common/Rate.h"

#include <algorithm>
#include <set>

namespace KT1::Core::AbortNav {

bool Eligible(const Def* d) { return d != nullptr && (d->builder || d->command); }

std::vector<int32_t> EligibleUnits(const State& s, const std::vector<Fact>& units) {
	std::vector<int32_t> out;
	std::set<int32_t> seen;
	for (const Fact& u : units) {
		if (!u.alive || !u.navigator || !seen.insert(u.id).second) continue;
		const auto it = s.defs.find(u.def);
		if (Eligible(it != s.defs.end() ? &it->second : nullptr)) out.push_back(u.id);
	}
	return out;
}

bool GuardOk(const State& s, int32_t player, int32_t now) {
	const auto it = s.lastBy.find(player);
	return it == s.lastBy.end() || now - it->second >= s.values.guardSteps;
}

void Stamp(State& s, int32_t player, int32_t now) { s.lastBy[player] = now; }

float Gap(const Def& builder, const Def& target, float centreDist) {
	const float b = std::max(builder.sideX, builder.sideZ);
	const float t = std::max(target.sideX, target.sideZ);
	return centreDist - b - t;
}

bool TransportMayDrop(const Values& v, float speed, float orderDist, float goalDist, float height, float hover) {
	return speed <= v.stillSpeed && orderDist <= v.orderMax && goalDist <= v.goalMax && height <= v.heightRatio * hover;
}

bool PacedTransportMayDrop(float speed, float distance, float height, float hover) {
	Values limits;
	limits.stillSpeed = Rate::Speed30(limits.stillSpeed);
	return TransportMayDrop(limits, speed, distance, distance, height, hover);
}

} // namespace KT1::Core::AbortNav
