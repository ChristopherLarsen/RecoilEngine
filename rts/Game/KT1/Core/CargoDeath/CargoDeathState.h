/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: cargo of a destroyed transport (ord_cargo_death.lua, REQ ORD-014): what the rule keeps. No engine include.

#ifndef KT1_CORE_CARGODEATH_STATE_H
#define KT1_CORE_CARGODEATH_STATE_H

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace KT1::Core::CargoDeath {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

enum Kind : int32_t { HOLD = 1, COMMAND = 2, REMOVE = 3, LANDED = 4 };   // DESIGN: a cargo unit's fate: codes

struct Fate {
	int32_t kind = HOLD, frame = 0;
	float x = 0, z = 0;
	template<class A> void Walk(A& a) { a(kind, frame, x, z); }
};
struct Place {   // from the transport's centre
	int32_t unit = 0;
	float dx = 0, dz = 0;
	template<class A> void Walk(A& a) { a(unit, dx, dz); }
};
struct Places {
	int32_t frame = 0;   // the kill's
	std::vector<Place> list;
	template<class A> void Walk(A& a) { a(frame, list); }
};
struct State {
	std::set<int32_t> inside, command;      // unit defs
	std::map<int32_t, Fate> fate;           // by cargo unit
	std::map<int32_t, Places> deferred, places;   // by transport: cargo of a falling one; offsets at its death
	std::map<int32_t, int32_t> handled, carrier;  // by transport: frame; by cargo: its transport
	std::vector<int32_t> orphans;
	template<class A> void Walk(A& a) { a(inside, command, fate, deferred, places, handled, carrier, orphans); }
};

// R7, R8: offsets from the transport's centre, each cut to the spread of the places
void Cut(std::vector<std::pair<float, float>>& offsets);

} // namespace KT1::Core::CargoDeath

#endif
