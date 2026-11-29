/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: the trace's engine side (Core/AMove/AMoveTrace.h; LUA-FREE H02). While kt1_trace names AMove and the system
// is off, so ord_orders.lua drives, a shadow of the task runs at the Lua's call sites, reads the engine, writes nothing
// and records each call with the answers it got. System Targeting must be on (in check mode its API answers neutrally, so nothing is recorded). Synced callers only:
//
//   Watch([arrival radius MU, repair threshold])   -> true: record (ask once, at load; the running data set's values)
//   TraceWalk({ unitID, ... }, { unitID, tag, kind, ... })     before the Lua walk: the units whose front order changed,
//                                                              and the task units the gadget holds a step for (OwnKind)
//   TraceStart(unitID, tag, x, y, z, { x, z, ... })            a task starts; the pathfinder's points the Lua got
//   TraceCap()                                                 before the Lua's group speed caps
//   TraceDied(unitID)                                          in UnitDestroyed
//   TraceRows()                                                where the Lua gives its compared rows

#ifndef KT1_RULES_AMOVE_TRACE_FEED_H
#define KT1_RULES_AMOVE_TRACE_FEED_H

struct lua_State;

namespace KT1::AMove {

// adds the calls above to the table on top of the stack (Spring.KT1.AMove)
void PushAMoveTrace(lua_State* L);
void ResetShadow();      // the game ends

} // namespace KT1::AMove

#endif
