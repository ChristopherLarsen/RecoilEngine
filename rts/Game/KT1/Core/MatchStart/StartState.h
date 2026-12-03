/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the match start (mch_start.lua, game_spawn.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_MATCHSTART_STATE_H
#define KT1_CORE_MATCHSTART_STATE_H

#include <cstdint>
#include <map>
#include <vector>

namespace KT1::Core::MatchStart {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

struct Place {
	float x = 0, y = 0, z = 0;
	template<class A> void Walk(A& a) { a(x, y, z); }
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
