/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: light units held while a heavy own unit passes (mov_own_pass.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_PASSHOLD_STATE_H
#define KT1_CORE_PASSHOLD_STATE_H

#include <cstdint>
#include <map>

namespace KT1::Core::PassHold {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: the save's format. 2: sent

struct Hold {
	int32_t heavy = 0;
	bool blocking = false, solid = false;   // its flags before
	int32_t sent = -1;                      // the step in which the heavy one, at rest on it, was first sent beside; -1: it was not
	template<class A> void Walk(A& a) { a(heavy, blocking, solid); a.Since(2, sent); }
};
// The heavy one has had its time to step beside. In a packed crowd the spot is taken: it drove against the others for good, shook them, and
// the light one was held for as long (SETTLE MIXED). Then both are let be, and the push of two at rest parts them.
constexpr bool GivesUp(int32_t sent, int32_t frame, int32_t steps) { return sent >= 0 && frame - sent >= steps; }
struct State {
	float apart = 0;                        // elmos beyond the two sizes at which the pair is apart again
	int32_t check = 1;                      // steps between looks
	std::map<int32_t, float> sizes;         // by unit def: elmos
	std::map<int32_t, Hold> open;           // by light unit
	template<class A> void Walk(A& a) { a(apart, check, sizes, open); }
};

} // namespace KT1::Core::PassHold

#endif
