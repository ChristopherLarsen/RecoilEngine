/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the match start (mch_start.lua, game_spawn.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_MATCHSTART_STATE_H
#define KT1_CORE_MATCHSTART_STATE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::MatchStart {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: the save's format; 2 adds the further players' starts

struct Place {
	float x = 0, y = 0, z = 0;
	template<class A> void Walk(A& a) { a(x, y, z); }
};
struct Seated {                            // a further player's start in a common army (Seats.h)
	int32_t team = 0, point = 0;           // point: from 1, 0: none
	std::string side;
	Place at;
	template<class A> void Walk(A& a) { a(team, point, side, at); }
};
struct State {
	bool revealed = false, hasLayout = false, begun = false, fixture = false;
	float protectSteps = 0, protectRadius = 0;
	std::map<int32_t, Place> positions;        // by team: where the layout puts it
	std::map<int32_t, int32_t> pointOf;        // by team: the point from 1
	std::map<int32_t, Place> spawned;          // by team: where it started (GG.StartPos)
	template<class A> void Walk(A& a) { a(revealed, hasLayout, begun, fixture, protectSteps, protectRadius, positions, pointOf, spawned); }
};

} // namespace KT1::Core::MatchStart

#endif
