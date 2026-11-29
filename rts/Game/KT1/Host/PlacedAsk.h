/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: a command rule asked from inside the Lua gadget it replaces, instead of by the Allow chain ahead of every
// gadget. For a rule whose replaced gadget ran after gadgets that stay: they see, refuse or take the command first, as
// they did. The rule declares it (its own Lua function), its chain validator then answers yes without running, and its
// Lua entry runs the validator under Check::Running with what the gadget was given.

#ifndef KT1_HOST_PLACED_ASK_H
#define KT1_HOST_PLACED_ASK_H

#include "Sim/Units/CommandAI/Command.h"

struct lua_State;

namespace KT1::PlacedAsk {

// The command of gadget:AllowCommand's arguments, which start at stack index `first`: unitID, unitDefID, teamID, cmdID,
// cmdParams, cmdOptions (its `coded` bits). Raises a Lua error on other arguments.
::Command ReadCommand(lua_State* L, int first);

} // namespace KT1::PlacedAsk

#endif
