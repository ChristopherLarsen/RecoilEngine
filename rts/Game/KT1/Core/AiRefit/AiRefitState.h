/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the computer opponent's aircraft at refit (ai_refit.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_AIREFIT_STATE_H
#define KT1_CORE_AIREFIT_STATE_H

#include <cstdint>
#include <map>
#include <vector>

namespace KT1::Core::AiRefit {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

struct Values {
	float fuel = 0, health = 0, done = 0;   // fractions
	float radius = 0;                       // elmos
	int32_t every = 1;                      // steps
	template<class A> void Walk(A& a) { a(fuel, health, done, radius, every); }
};
struct State {
	Values values;
	std::map<int32_t, float> kinds;         // by unit def: its fuel capacity, 0: none
	std::map<int32_t, int32_t> refitting;   // aircraft -> structure
	// Aircraft waiting for a slot cannot finish until those on the pad leave.
	std::map<int32_t, std::vector<int32_t>> Docked(const std::map<int32_t, int32_t>& padOf) const {
		std::map<int32_t, std::vector<int32_t>> batches;
		for (const auto& [id, pad] : refitting)
			if (const auto at = padOf.find(id); at != padOf.end() && at->second == pad) batches[pad].push_back(id);
		return batches;
	}
	template<class A> void Walk(A& a) { a(values, kinds, refitting); }
};

} // namespace KT1::Core::AiRefit

#endif
