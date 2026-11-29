/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what the busy-unit turn does for a unit (TurnStep.h TurnWork), one pure function an action
// (LUA-FREE S05 on mode). So far: the strip of engine work ahead of a patrol or fight order (ord_orders.lua
// StripEngineWork and RS.Strip; REQ ORD-004 v1 R2, R5). No engine include.

#ifndef KT1_CORE_ORDERS_TURN_ACTIONS_H
#define KT1_CORE_ORDERS_TURN_ACTIONS_H

#include <vector>

#include "TurnStep.h"

namespace KT1::Core::Orders {

// appends, in queue order, the entries of queue[0 .. below-1] the turn removes (QueueRules.h RemovesEngineWork over
// unit.own and unit.unarmedAttacks); the queue is the one read before the turn, as the Lua walks it
void StripEntries(const TurnUnit& unit, int32_t below, std::vector<TurnStrip>& out);

} // namespace KT1::Core::Orders

#endif
