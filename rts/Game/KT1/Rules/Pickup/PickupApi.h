/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup: for another native system.

#ifndef KT1_RULES_PICKUP_API_H
#define KT1_RULES_PICKUP_API_H

#include <cstdint>
#include <string>

namespace KT1::PickupApi {
std::string Dropped(int32_t unit);   // why its load order was dropped, for a log; "nil": it was not
void FactoryOrders(bool on);         // set while a factory copies its rally orders to a new unit (port 13-029)
}

#endif
