/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Pickup: for another native system.

#ifndef KT1_RULES_PICKUP_API_H
#define KT1_RULES_PICKUP_API_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/Orders/OrdersState.h"
#include "Game/KT1/Core/Pickup/LoadOnto.h"
#include "Game/KT1/Core/Rally/RallyState.h"

namespace KT1::PickupApi {
std::string Dropped(int32_t unit);   // why its load order was dropped, for a log; "nil": it was not
// MO10: `cargo` waits below `transport` for its load: the transport takes it from where it is
bool HandedOver(int32_t transport, int32_t cargo);
// the other riders of its load that wait there too, in the order of their loads: they rise in the same step
std::vector<int32_t> BoardWith(int32_t transport, int32_t cargo);
// the riders that have a place on `transport` ahead of `cargo` and are not aboard yet, in the order the places were given; all of them when
// `cargo` is in no load of it
std::vector<int32_t> PlacedBefore(int32_t transport, int32_t cargo);
// MO10: `rider`'s load order onto `transport` is at the front of its queue
Core::Pickup::OntoFront OntoAtFront(int32_t rider, int32_t transport);
// UI-GAP-024 v6 R8: the loads that waited behind `transport`'s ferry order, its route gone. run: that order ended and the loads are its
// next ones; else a new order took the place of all of them, and the units' load orders end too
void HeldLoads(int32_t transport, const std::vector<Core::Orders::FerryHeld>& held, bool run);
void FactoryOrders(bool on);                       // set while a factory copies its rally orders to a new unit (port 13-029)
void FromFactory(int32_t unit, int32_t factory);   // a factory finished `unit` (Q-PORT11D-A: a ferry guarding it may take it)
bool Ferried(int32_t factory, int32_t unit);       // a transport that guards the factory can carry the unit
// true: `unit` waits by the factory for that transport; it gets no order of `rally` now, and never the moves it begins with
bool WaitForFerry(int32_t unit, int32_t factory, const std::vector<Core::Rally::KeptOrder>& rally);
void ExitOrders(bool on);                          // set while Rally sends a unit off: those orders are not its owner's
}

#endif
