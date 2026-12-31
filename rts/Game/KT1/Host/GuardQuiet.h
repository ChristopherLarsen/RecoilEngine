/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host, picture side (config KT1GuardQuiet): a guard walks to a place that moves with its charge, so its walk is aimed anew whenever that
// place enters another cell. The rule takes the old move out and puts the new one in, and the interface used to hear all four parts of that
// through Lua, for every guard. With the switch on only the order lines hear it, directly. The match hears everything as before.

#ifndef KT1_HOST_GUARD_QUIET_H
#define KT1_HOST_GUARD_QUIET_H

struct Command;

namespace KT1::GuardQuiet {

// the orders given to `unit` between these two aim its walk anew
void Begin(int unit);
void End();

// the interface is about to be told of an order given to the unit, or of one that ended; true: it need not be
bool Given(int unit, const ::Command& order);
bool Done(int unit, const ::Command& order);

} // namespace KT1::GuardQuiet

#endif
