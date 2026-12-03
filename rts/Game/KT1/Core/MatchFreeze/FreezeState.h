/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the match stopped at its end (mch_freeze.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_MATCHFREEZE_STATE_H
#define KT1_CORE_MATCHFREEZE_STATE_H

#include <cstdint>
#include <map>

namespace KT1::Core::MatchFreeze {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format
constexpr int32_t RUNNING = -1;

struct Store {
	float metal = 0, energy = 0;
	template<class A> void Walk(A& a) { a(metal, energy); }
};
struct State {
	int32_t at = RUNNING;                  // the step the match stopped
	std::map<int32_t, Store> stores;       // by team
	bool Frozen() const { return at != RUNNING; }
	template<class A> void Walk(A& a) { a(at, stores); }
};

} // namespace KT1::Core::MatchFreeze

#endif
