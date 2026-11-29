/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a tracking pass in a trace (LUA-FREE H02, Core/Trace/TraceFile.h). The input is one row per pass
// holding a whole TrackInput (TrackRecord.h) field by field; the first row carries the init. The columns, under the
// check helper's keys:
//   stale_due     (unit, 0, 0)  every tracked move after the pass: the first step the stuck rule can end it, -1 never
//   giveup_due    (unit, 0, 0)  the same for the give-up time
//   stop_x, stop_z (unit, 0, 0) the rules params ord_stop_x and ord_stop_z, at the passes that write them
//   order_failed  (unit, 0, 0)  a move ended as completed-with-failure: the step (rules param order_failed)
//   orders_given  (unit, 0, 0)  one row an order, in the order given: command id, options, then the parameters
// The replay: Test/Orders/OrdersTraceTest.cpp (trace case Orders). No engine include.

#ifndef KT1_CORE_ORDERS_TRACK_TRACE_H
#define KT1_CORE_ORDERS_TRACK_TRACE_H

#include "TrackRecord.h"
#include "Game/KT1/Core/Trace/TraceReplay.h"

namespace KT1::Core::Orders {

void Put(Trace::Bytes& bytes, const TrackInput& in);
// false: the bytes are short, left over, or hold a count or a kind out of range; `in` is then not to be used
bool Get(Trace::ByteReader& bytes, TrackInput& in);

// a pass's computed columns, for a replay's EndStep
void GiveTrackColumns(const TrackOutput& out, const TrackOrderIds& ids, Trace::Outputs& columns);

} // namespace KT1::Core::Orders

#endif
