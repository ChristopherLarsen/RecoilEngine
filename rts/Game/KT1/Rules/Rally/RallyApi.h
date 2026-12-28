/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally: for the engine's factory code.

#ifndef KT1_RULES_RALLY_API_H
#define KT1_RULES_RALLY_API_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Core/Rally/RallyState.h"

class CUnit;

namespace KT1::RallyApi {
std::vector<Core::Rally::ExitPoint> ExitPoints(const CUnit& factory, const CUnit& leaving);   // none: empty
int32_t AssistOf(int32_t factory);   // the factory it assists (FAC-002 R10), -1: none
void GiveKept(int32_t unit, const std::vector<Core::Rally::KeptOrder>& orders);   // rally orders, behind the unit's own
// SP5a: the player's rally of a mobile factory given to a unit it made; false: it has none. `queued`: behind the unit's orders
bool Give(int32_t unit, int32_t factory, bool queued);
// a new plane still over its factory, its current order the factory's own rally: not there yet, however near that lies
bool Launching(const CUnit& unit);
}

#endif
