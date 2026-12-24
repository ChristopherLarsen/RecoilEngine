/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally: for the engine's factory code.

#ifndef KT1_RULES_RALLY_API_H
#define KT1_RULES_RALLY_API_H

#include <cstdint>

namespace KT1::RallyApi {
int32_t AssistOf(int32_t factory);   // the factory it assists (FAC-002 R10), -1: none
// SP5a: the player's rally of a mobile factory given to a unit it made; false: it has none. `queued`: behind the unit's orders;
// `ferried`: without the leading moves, which its transport flies
bool Give(int32_t unit, int32_t factory, bool queued, bool ferried);
// where a transport that ferries for a mobile factory sets its cargo down: the last leading move of the rally, else the factory's own point
bool FerryGoal(int32_t factory, float& x, float& z);
}

#endif
