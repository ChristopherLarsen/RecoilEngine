/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the start point a new patrol adds (ORD-004 v14 R16, owner 2026-12-18 "Yes, loop A-B-C"). No engine
// include. The original (CWldSession, read for reference) anchors a queued patrol at the last queued order's position and
// an unqueued one at the unit; a patrol already in the queue gets no second start.

#ifndef KT1_CORE_ORDERS_PATROL_START_H
#define KT1_CORE_ORDERS_PATROL_START_H

namespace KT1::Core::Orders {

// Who the order is from. A factory passing its player-set rally queue on to a new unit gives it for the player (FAC
// rally, L20180/L20183); a scene script or a gadget's own patrol holds only its points (UI-153 v11 R25).
enum class OrderOrigin { Player, Script };

inline bool AddsPatrolStart(OrderOrigin origin, bool queueHasPatrol) {
	return origin == OrderOrigin::Player && !queueHasPatrol;
}

// DS-000005 (parity: FAF ProcessIssuedUnitCommand / AddCommandToQueue have no near-click cancel): a patrol click never
// cancels a queued patrol point (its own start, or another point) by the stock COMMAND_CANCEL_DIST test
inline bool PatrolNearClickCancels(bool newIsPatrol, bool queuedIsPatrol) { return !(newIsPatrol && queuedIsPatrol); }

// DS-000135 (parity: FAF drops a repeat only when it replaces the queue; a queued order is always appended): a queued
// order on a unit that an earlier order already targets keeps that order and joins the queue behind it
inline bool SameTargetCancels(bool queued, bool sameTarget) { return sameTarget && !queued; }

// DS-000178 (parity: FAF CUnitCommandQueue::AddCommandToQueue appends every queued order): a queued order never cancels an
// earlier one and is never dropped for lying near one. Build orders keep their footprint test.
inline bool QueuedOrderJoins(bool queued, bool build) { return queued && !build; }

// DS-000016 (parity: FAF ResolveGroupMoveAnchorOrDetectPatrol is group-wide): with shift, one member already patrolling
// means no member of the group patrol gets a start; each gets only the clicked point.
inline bool GroupPatrolAddsStart(bool shift, bool anyMemberHasPatrol, bool memberHasPatrol) {
	return !(shift && (anyMemberHasPatrol || memberHasPatrol));
}

// DS-000016 (parity: FAF CWldSession ResolveGroupMoveAnchorOrDetectPatrol reads the last queued order only): a unit
// counts as already patrolling when its last queued order is a patrol, not when a patrol sits earlier in its queue
inline bool QueueEndsInPatrol(bool hasTail, bool tailIsPatrol) { return hasTail && tailIsPatrol; }

struct StartPoint { float x = 0, y = 0, z = 0; };

// shift: queued behind the current orders. tail: the last queued order, when there is one.
inline StartPoint PatrolStartPoint(bool shift, bool hasTail, bool tailIsPatrol, bool tailHasPos, StartPoint tail, StartPoint unit) {
	return shift && hasTail && tailHasPos && !tailIsPatrol ? tail : unit;
}

} // namespace KT1::Core::Orders

#endif
