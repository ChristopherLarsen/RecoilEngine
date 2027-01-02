/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: light units held while a heavy own unit passes (mov_own_pass.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_PASSHOLD_STATE_H
#define KT1_CORE_PASSHOLD_STATE_H

#include <cstdint>
#include <map>
#include <optional>

namespace KT1::Core::PassHold {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: the save's format. 2: sent

struct Hold {
	int32_t heavy = 0;
	bool blocking = false, solid = false;   // its flags before
	template<class A> void Walk(A& a) { a(heavy, blocking, solid); }
};
// Whether a light one may be held. One that is not solid is in another rule's hands (made in a mobile factory's bay): its flags, noted now
// and given back at the release, would leave it not solid for good.
constexpr bool MayHold(bool there, bool heavyThere, bool solid) { return there && heavyThere && solid; }
// A heavy one has had its time to step beside. In a packed crowd the spot is taken: it drove against the others for good, or went from one
// light one to the next, shook them, and they were held for as long (SETTLE MIXED). Then all are let be, and the push of two at rest parts
// them. One time for all its trips: sent is the step of the first.
constexpr int32_t GAVE_UP = -1;   // in place of that step: it is not sent again before its next order
constexpr bool GivesUp(int32_t sent, int32_t frame, int32_t steps) { return sent != GAVE_UP && frame - sent >= steps; }
struct State {
	float apart = 0;                        // elmos beyond the two sizes at which the pair is apart again
	int32_t check = 1;                      // steps between looks
	std::map<int32_t, float> sizes;         // by unit def: elmos
	std::map<int32_t, Hold> open;           // by light unit
	std::map<int32_t, int32_t> sent;        // by heavy unit at rest: the step in which it was first sent beside, or GAVE_UP
	template<class A> void Walk(A& a) { a(apart, check, sizes, open); a.Since(2, sent); }
	// another rule takes the unit: its hold ends, and its own flags are handed out once
	std::optional<Hold> LetGo(int32_t light) {
		const auto it = open.find(light);
		if (it == open.end()) return std::nullopt;
		const Hold h = it->second;
		open.erase(it);
		return h;
	}
};

} // namespace KT1::Core::PassHold

#endif
