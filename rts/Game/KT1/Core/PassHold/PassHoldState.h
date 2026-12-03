/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: light units held while a heavy own unit passes (mov_own_pass.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_PASSHOLD_STATE_H
#define KT1_CORE_PASSHOLD_STATE_H

#include <cstdint>
#include <map>

namespace KT1::Core::PassHold {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

struct Hold {
	int32_t heavy = 0;
	bool blocking = false, solid = false;   // its flags before
	template<class A> void Walk(A& a) { a(heavy, blocking, solid); }
};
struct State {
	float apart = 0;                        // elmos beyond the two sizes at which the pair is apart again
	int32_t check = 1;                      // steps between looks
	std::map<int32_t, float> sizes;         // by unit def: elmos
	std::map<int32_t, Hold> open;           // by light unit
	template<class A> void Walk(A& a) { a(apart, check, sizes, open); }
};

} // namespace KT1::Core::PassHold

#endif
