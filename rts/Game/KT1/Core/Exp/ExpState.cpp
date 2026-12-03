/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: ExpState.h, as spc_exp.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Exp/ExpState.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Exp {

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

bool State::IsRemnant(int32_t unit) const {
	return std::any_of(live.begin(), live.end(), [unit](const Live& r) { return r.unit == unit; });
}

void State::Drop(size_t i) {
	live[i] = live.back();
	live.pop_back();
}

void State::BuildEnded(int32_t carrier) {
	const auto it = building.find(carrier);
	building[carrier] = std::max(0, (it != building.end() ? it->second : 1) - 1);
}

bool State::Leaves(int32_t def, bool removed, bool reclaimed) const {
	const Def& d = Of(def);
	if (d.spawn == 0) return false;
	return (!removed || (reclaimed && d.remnant.reclaim)) && (!reclaimed || d.remnant.reclaim);
}

int32_t Steps(float seconds, int32_t stepsPerSecond) {
	return static_cast<int32_t>(std::floor(seconds * static_cast<float>(stepsPerSecond) + 0.5f));   // DESIGN: rounds as the Lua
}

} // namespace KT1::Core::Exp
