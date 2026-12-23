/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: queue handling beside the turn (ord_orders.lua CommandFallback, UnitCmdDone, the transport load and
// set-down clocks, the ferry route and the self-destruct countdown; REQ ORD-001 v1 R2, MOV-020 v2, ORD-007 v2,
// ORD-010 v6 R4, ORD-011 v4). Pure decisions over the clocks in State. No engine include.

#ifndef KT1_CORE_ORDERS_QUEUE_HANDLING_H
#define KT1_CORE_ORDERS_QUEUE_HANDLING_H

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "OrdersState.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

// ---- the cancel-distance cut (DS-000004) ------------------------------------------------------------------------
// The stock command AI finishes a move within cancelDistance when any move-like command follows. FAF has no such cut: a
// queued Guard, Attack, Reclaim, Patrol... starts only once the move ends at its goal. The cut is kept only when the next
// move-like command is a plain Move, which the waypoint step (ORD-001 R2) then corrects.
inline bool CancelDistanceCut(bool moreMoveCommands, bool nextIsPlainMove) { return moreMoveCommands && nextIsPlainMove; }

// ---- the queue's length (DS-000148) -----------------------------------------------------------------------------
// Parity: a unit whose queue holds more than 500 orders takes no further queued order; an order that replaces the queue is
// always taken. A factory's production and rally lists have no such limit.
inline constexpr size_t MAX_QUEUE_BEFORE_APPEND = 500;
inline bool QueueTakesOrder(bool queued, size_t queueSize) { return !queued || queueSize <= MAX_QUEUE_BEFORE_APPEND; }

// ---- the waypoint step -------------------------------------------------------------------------------------------

struct WaypointParams {
	float arrive = 0;                // the arrival radius, elmos
	float noProgress = 0;            // steps
	float progress = 0;              // elmos
	float nearRadii = 0;
	float anywhereFactor = 0;
	float restSpeed = 0;             // elmos per step
	float restSteps = 0;             // steps at rest
	float goalFloorShare = 0;
	float goalShare = 0;
	float same = 0;                  // elmos: a goal-cell record matches within this
	bool stepAll = false;
};
WaypointParams MakeWaypointParams(const OrdersConfig& config);

// the record whose stopping point is (restX, restZ)
inline constexpr float GOAL_CELL_EPS = 1e-3f;   // DESIGN: goal-cell record matching tolerance in elmos
bool FindGoalCell(std::span<const GoalCellRecord> records, float restX, float restZ, float same, GoalCellRecord& out);
void AddGoalCell(std::vector<GoalCellRecord>& records, const GoalCellRecord& record, int32_t keep);

// Why a unit on a waypoint step may stand still without the stuck clocks running.
// PARITY (faf-re CAiPathNavigator.cpp:1835, read): only UNITSTATE_Immobile is excused, our script's motion lock. A stun does not
// set that state and its navigator runs on, so a stunned unit counts as standing, and so does one that turns without moving.
// DESIGN: the gap queue is ours (PTH-009 v2 R2): a unit waiting its turn there does not give up.
struct StandCauses {
	bool scriptLock = false;         // legs coming out, a gun unpacked
	bool waitsAtGap = false;
	bool stunned = false;
};
constexpr bool WaypointHeld(const StandCauses& c) { return c.scriptLock || c.waitsAtGap; }

struct WaypointFacts {
	float ux = 0, uz = 0;            // the unit
	float vx = 0, vz = 0;            // its velocity, elmos per step
	float x = 0, z = 0;              // the command's point (parameters 1 and 3)
	float orderedX = 0, orderedZ = 0;   // the ordered point (a goal-cell record's), else the command's
	float offset = 0;                // between the stopping point and the ordered point
	float radius = 0;                // the def's advance radius, else the arrival radius
	bool hasAdvance = false;         // the def has its own advance radius
	bool held = false;               // WaypointHeld: standing still does not count
	Step now = NO_STEP;
};
struct WaypointAnswer {
	bool finished = false;           // CommandFallback's second result (the first is always true)
	bool setGoal = false;            // set the unit's move goal at the command's point with goalRadius
	float goalRadius = 0;
};
WaypointAnswer RunWaypoint(WaypointStep& step, const WaypointFacts& facts, const WaypointParams& p);

// UnitCmdDone of a move: does a cut point need a step, and to where? (internal moves never do; a unit on the fork's move
// type only when more moves follow)
struct MoveDoneFacts {
	bool internal = false;
	bool failed = false;             // the unit could not get there: no step presses on to the point, the next order starts
	bool ownMove = false;
	bool moreMoves = false;          // another move waits within the first MORE_MOVES_READ entries
	bool toOrdered = false;          // the def has an advance radius, or step_all: the step drives to the ordered point
	float ux = 0, uz = 0;
	float x = 0, y = 0, z = 0;       // the done command's point
	float radius = 0;
};
constexpr int32_t MORE_MOVES_READ = 4;   // DESIGN: entries looked at for a following move
bool PlanWaypointStep(const MoveDoneFacts& facts, std::span<const GoalCellRecord> records, const WaypointParams& p,
                      WaypointDue& due);

// ---- transports --------------------------------------------------------------------------------------------------

struct TransportParams {
	float stepsPerSecond = 0;
	float askGap = 0;                // steps
	float dropHold = 0;              // steps
	float reverseHold = 0;           // steps
	int32_t askHalf = 0;             // steps: half the engine's slow update
	bool reverseOrder = false;
};
TransportParams MakeTransportParams(const OrdersConfig& config);

struct TransportTimes {
	float loadS = 0;
	float unloadS = 0;
	float dropAccuracy = 0;          // elmos
	float intervalS = -1;            // DESIGN: -1 = no set-down interval
};
TransportTimes TimesFor(const OrdersConfig& config, const DefFacts& transport);
// PARITY (faf-re CAiTransportImpl TransportDetachAllUnits, read): a transport that unloads all at once lets every rider go
// in the step of the first, whatever times its code row gives. DESIGN: a def with an interval of its own (UnloadPaced) keeps it.
void SetDownTogether(TransportTimes& times, const DefFacts& transport);

// a load or unload order reached the transport (UnitCommand): keeps the pickup order's clock over its hand-over, and
// ignores an order queued behind others
void NoteTransportOrder(OrderClock& clock, ClockKind kind, Step now, bool pickup, bool queuedBehind);
// the clock counts from the order for transports that unload all at once, else from the first ask
Step OrderStart(const OrderClock& clock, ClockKind kind, Step now, bool unloadAll);
// one ask of the engine; true: attach, or set down, now (the gate then ends)
bool AskLoad(GateClock& gate, UnitId cargo, Step now, Step orderStart, float loadS, const TransportParams& p);
bool AskUnload(GateClock& gate, UnitId cargo, Step now, Step orderStart, float unloadS, float intervalS,
               const TransportParams& p);
// keeps a hold alive; true while it lasts (refuse), false once it has run `holdSteps`
bool Holding(HoldClock& hold, Step now, float holdSteps, const TransportParams& p);
bool OffDropPoint(float x, float z, float orderX, float orderZ, float accuracy);

// ---- the ferry (ORD-007 v2 R4, R5) --------------------------------------------------------------------------------

struct FerryParams {
	Step period = 1;
	float leaveDelay = 0;            // steps
	float gather = 0;                // elmos
	float dropRadius = 0;
	float returnDistance = 0;
	float stillSpeed = 0;            // elmos a step
	float waitDistance = 0;          // elmos
};
FerryParams MakeFerryParams(const OrdersConfig& config);

// `guarding`: the units guarding the marker within gather and not carried, ascending. Updates arrivals and `waiting`
// (arrival step, then id).
void NoteWaiting(FerryRoute& route, std::span<const UnitId> guarding, Step now);
enum class TripState : uint8_t {
	NotOnTrip,
	Busy,        // on the way out or unloading: nothing to do
	Unload,      // arrived with cargo and no order: order the set-down again
	Done,        // all set down: stop each of `trip`, then clear it and go on
};
TripState CheckTrip(const FerryRoute& route, bool queueEmpty, int32_t carried);
bool LeaveDue(const FerryRoute& route, int32_t carried, bool full, Step now, const FerryParams& p);
void BeginTrip(FerryRoute& route, std::span<const UnitId> carried, Step now);
bool ReturnNeeded(float x, float z, float markerX, float markerZ, const FerryParams& p);
struct FerryFacts;
// UI-GAP-024 v3 R6: the transport waits beside the marker, wait_standoff from it on its own side
void WaitSpot(const FerryFacts& f, const FerryParams& p, float& wx, float& wz);

// One ferry visit (Lua Ferry(t, fr)) as the ordered writes the adapter gives, in the Lua's order.
struct FerryAction {
	enum class Kind : uint8_t {
		Stop,          // CMD_STOP to `unit` (a trip unit set down)
		Load,          // CMD_LOAD_UNITS `unit`, queued (SHIFT) when `queued`
		NoteRefused,   // Cargo NoteRefused(t, count) for the units left behind
		Unload,        // count == 1: CMD_UNLOAD_UNIT at the end point; else CMD_UNLOAD_UNITS with the drop radius;
		               // `queued`: first through the route points
		MoveBack,      // CMD_MOVE to the marker
		Return,        // back through the route points in reverse, then to the marker's wait spot
	};
	Kind kind = Kind::Stop;
	UnitId unit = NO_UNIT;
	int32_t count = 0;
	bool queued = false;
	bool operator==(const FerryAction&) const = default;
};
// What the visit reads from the world; the load choice (GG.SpcCargo.SelectLoad) is the cargo system's.
class FerryWorld {
public:
	virtual ~FerryWorld() = default;
	virtual bool SetDown(UnitId unit) const = 0;   // alive and not carried
	virtual void SelectLoad(std::span<const UnitId> waiting, std::vector<UnitId>& taken, std::vector<UnitId>& left) const = 0;
	virtual bool Full() const = 0;
};
struct FerryFacts {
	std::span<const UnitId> guarding;   // see NoteWaiting
	std::span<const UnitId> carried;    // the transport's cargo, in its order
	bool queueEmpty = true;
	bool frontIsLoad = false;
	float x = 0, z = 0;                 // the transport
	float speed = 0;                    // the transport's, elmos a step
	int32_t boarding = 0;               // riders ordered onto the transport, not yet aboard (UI-GAP-024 v4 R7)
	float markerX = 0, markerZ = 0;
};
void PlanFerry(FerryRoute& route, const FerryFacts& facts, const FerryWorld& world, Step now, const FerryParams& p,
               std::vector<FerryAction>& out);
// Lua UnitUnloaded: a unit of the trip is stopped the moment it is set down (its guard order would walk it back)
bool StopOnSetDown(const FerryRoute& route, UnitId cargo);

// An accepted direct order replaces the old route, including any step
// deferred until the next frame. Goal cell records belong to the adapter.
inline void ResetWaypoint(State& s, UnitId unit) {
	const auto slot = s.SlotOf(unit);
	if (slot == DenseIndex::NONE) return;
	s.waypointUnits.Erase(unit);
	s.waypointDue[slot] = WaypointDue{};
	s.waypointStep[slot] = WaypointStep{};
}

// Lua GameFrame: for u, p in SortedPairs(waypointDue) do ... INSERT the waypoint step; waypointDue[u] = nil. Visits the
// units due at the call, ascending, reading each point at its visit. give(due) runs BEFORE the entry is cleared, so a
// point set for the same unit during the insert (the command it displaces reported done) is lost with it, as in the
// Lua. known(u) false: skipped and kept; not in the state: dropped.
struct DueWaypoint {
	UnitId unit = NO_UNIT;
	float x = 0, y = 0, z = 0;
	bool operator==(const DueWaypoint&) const = default;
};
template <typename Known, typename Give>
void GiveDueWaypoints(State& s, Known&& known, Give&& give) {
	const std::vector<UnitId> ids(s.waypointUnits.Ids().begin(), s.waypointUnits.Ids().end());
	for (const UnitId u : ids) {
		if (!known(u) || !s.waypointUnits.Contains(u)) continue;
		const auto slot = s.SlotOf(u);
		if (slot != DenseIndex::NONE) {
			const WaypointDue d = s.waypointDue[slot];
			if (d.active) give(DueWaypoint{u, d.x, d.y, d.z});
		}
		const auto after = s.SlotOf(u);   // looked up again: give may change the state
		if (after != DenseIndex::NONE) s.waypointDue[after] = WaypointDue{};
		s.waypointUnits.Erase(u);
	}
}

// ---- self-destruct (ORD-010 v6 R4) --------------------------------------------------------------------------------

Step SelfDestructAt(Step now, float delayS);
// ORD-010 v10 R4: the countdown a self-destruct order leaves on a unit. Kill-selected (killNow) dies this step, whatever
// runs; otherwise a running countdown is cancelled (NO_STEP), and a unit with none starts one of the delay (0 for a unit
// whose data sets the instant flag).
Step SelfDestructNext(Step running, Step now, float delayS, bool instant, bool killNow);
// ORD-010 v11 R4 (PARITY: the original's toggle only cancels, for the whole selection, when any selected unit counts
// down): one unit's toggle within the order batch b of team at step now. running: the unit's countdown before. Returns
// the countdowns to write, in order (NO_STEP: none). Kill-selected does not come here.
std::vector<std::pair<UnitId, Step>> SelfDestructToggle(SelfDestructBatch& b, UnitId unit, int team, Step running, Step now,
	float delayS, bool instant);
inline constexpr float SELFD_NOW = 1.0f;   // DESIGN: the self-destruct order's first parameter that asks for kill-selected
// Lua: for u, at in SortedPairs(selfd) do if f >= at then selfd[u] = nil; DestroyUnit(u, true). Visits the units
// counting down at the call, ascending, reading each countdown at its visit and clearing it before kill(u): what an
// earlier kill does to a later unit's countdown holds, as in the Lua. known(u) false: skipped and kept; not in the
// state: dropped.
template <typename Known, typename Kill>
void KillDueSelfDestructs(State& s, Step now, Known&& known, Kill&& kill) {
	const std::vector<UnitId> ids(s.selfDestructUnits.Ids().begin(), s.selfDestructUnits.Ids().end());
	for (const UnitId u : ids) {
		if (!known(u) || !s.selfDestructUnits.Contains(u)) continue;
		const auto slot = s.SlotOf(u);
		if (slot == DenseIndex::NONE) { s.selfDestructUnits.Erase(u); continue; }
		const Step at = s.selfDestruct[slot];
		if (at == NO_STEP || now < at) continue;
		s.selfDestruct[slot] = NO_STEP;
		s.selfDestructUnits.Erase(u);
		kill(u);
	}
}

} // namespace KT1::Core::Orders

#endif
