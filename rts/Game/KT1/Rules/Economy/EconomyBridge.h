/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: Spring.KT1.Economy for the Lua that still runs (LUA-FREE ECON step S17). GG.Eco becomes a thin table over
// it. The engine never calls Lua: Step is resumable, and game_eco.lua's stub drives it.
//
//   Step()                                   -> nothing | "grant", handle, share
//   Step(handle, ok)                            the grant ran (ok false: it failed, not charged) -> as above
//   Request(team, m, e, unitID | nil)        -> handle     the stub keeps the closure under it
//   Gain(team, m, e)
//   SetValues(table)                            the active eco values (a test's fixture overlay)
//   Facts(table)                                inputs only Lua knows, before Step: frozen (MATCH), free = { [team] = s }
//                                               (GG.FixedBuild, dev), overflow = { [team] = bool } (MATCH)
//   Stored, Income, Rate, BookedSettles, RequestedDrawn, RequestedAsked(team, unitID | nil), OverflowGiven, PowerFraction, FieldScale, UpkeepOn,
//   UpkeepShare, UpkeepEnergy, Adjacency        the reads of EconomyApi.h, same names and arguments
//   SetBuildSpeed, SetBase, SetExtra, SetAdjacency, SetProductionOff, SetWorkSuspended, AddUpkeep
//   TotalDrawn(team) -> m, e                     all settles (GG.Eco.drawn)
//   UnitCreated, UnitFinished, UnitDestroyed(unitID)   the stub forwards its call-ins, in its own place among gadgets
//
// Check mode: the stub makes the same calls beside the Lua economy (the shadow settles them, Step grants nothing) and
// reports the Lua's results through Spring.KT1.Check. Writes outside synced Lua do nothing.
#ifndef KT1_RULES_ECONOMY_BRIDGE_H
#define KT1_RULES_ECONOMY_BRIDGE_H

struct lua_State;

namespace KT1::Economy {

void PushEconomyBridge(lua_State* L);   // fills Spring.KT1.Economy (Rule::PushLua)

} // namespace KT1::Economy

#endif
