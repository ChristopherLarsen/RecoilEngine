/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: small unit and prop rules (map_crush_props, mov_trees, game_mapopts, anm_hold): what the rule keeps. No engine include.

#ifndef KT1_CORE_TOUCHES_STATE_H
#define KT1_CORE_TOUCHES_STATE_H

#include <cstdint>
#include <map>
#include <vector>

namespace KT1::Core::Touches {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format
constexpr float RELEASE_HOLD_S = 0.6f;   // DESIGN (anm_hold.lua): seconds a product is held at its release animation

struct State {
	bool begun = false, thinned = false;
	std::map<int32_t, bool> felled;        // by feature: knocked over
	std::map<int32_t, int32_t> holds;      // by unit: the step its release hold ends
	std::vector<int32_t> Due(int32_t step) const {
		std::vector<int32_t> out;
		for (const auto& [unit, until] : holds) if (step >= until) out.push_back(unit);
		return out;
	}
	template<class A> void Walk(A& a) { a(begun, thinned, felled, holds); }
};

} // namespace KT1::Core::Touches

#endif
