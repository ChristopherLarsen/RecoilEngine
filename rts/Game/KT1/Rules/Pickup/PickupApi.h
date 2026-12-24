/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup: for another native system.

#ifndef KT1_RULES_PICKUP_API_H
#define KT1_RULES_PICKUP_API_H

#include <cstdint>
#include <string>
#include <vector>

namespace KT1::PickupApi {
std::string Dropped(int32_t unit);   // why its load order was dropped, for a log; "nil": it was not
// MO10: `cargo` waits below `transport` for its load: the transport takes it from where it is
bool HandedOver(int32_t transport, int32_t cargo);
// the other riders of its load that wait there too, in the order of their loads: they rise in the same step
std::vector<int32_t> BoardWith(int32_t transport, int32_t cargo);
void FactoryOrders(bool on);
bool Ferried(int32_t factory, int32_t unit);       // SP5a: a transport that guards this mobile factory can carry the unit
void FromFactory(int32_t unit, int32_t factory);   // a factory finished `unit` (Q-PORT11D-A: a ferry guarding it may take it)         // set while a factory copies its rally orders to a new unit (port 13-029)
}

#endif
