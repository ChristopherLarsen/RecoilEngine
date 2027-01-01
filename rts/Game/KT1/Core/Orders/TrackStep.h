/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: one pass of the move tracking (ord_orders.lua TrackMoves; REQ PTH-003 v2 R1, R7, PTH-004 v3 R3, R5).
// The live adapter and the offline replay (H02) run the same walk, WalkTracking: only the port differs. The walk asks
// the port in the Lua's order, and asks a question only where the Lua asks it (InsideStructure: of every tracked
// mover), so a fill is run only when it is due.
//
// Declared state: State move and moveUnits, fresh and freshUnits, stop, failedAt, failures, changes, fillSquaresUsed, refillTurn,
// routeEngine and defs; beside it TrackParams and TrackSettings. The walk reads nothing else.
//
// The order of visits is the Lua's RS.Movers: the units handed in, in their order, then every other tracked unit,
// ascending. The recorded form of a pass (TrackInput) is TrackRecord.h; its trace form TrackTrace.h. No engine include.

#ifndef KT1_CORE_ORDERS_TRACK_STEP_H
#define KT1_CORE_ORDERS_TRACK_STEP_H

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "MoveTracking.h"
#include "OrdersState.h"

namespace KT1::Core::Orders {

// what the walk reads of every unit it visits
struct TrackFacts {
	UnitId unit = NO_UNIT;
	int32_t defId = 0;
	bool carried = false;            // Spring.GetUnitTransporter(u) ~= nil
	bool stunned = false;            // Spring.GetUnitIsStunned(u): stunned, or still being built
	bool hasCommand = false;         // the queue's first entry exists; the next five describe it
	CommandKind kind = CommandKind::Other;
	bool internal = false;           // OPT_INTERNAL is set
	uint32_t tag = 0;
	float goalX = 0, goalZ = 0;      // parameters 1 and 3
	float x = 0, z = 0;              // Spring.GetUnitPosition(u): the base position
	float speed = 0;                 // GetUnitVelocity's fourth result, elmos per step
	uint32_t nextTag = 0;            // the order behind the first; 0: none. Not in the trace
};

// from Spring.GetUnitMoveTypeData(u)
struct RouteFacts {
	bool routeWaits = false;         // supcomRouteWaits ~= nil
	Step endStep = NO_STEP;          // supcomRouteEndFrame; NO_STEP: none (the Lua's or -1)
	bool exactGoal = false;          // supcomExactGoal == true
	bool holdsCross = false;         // PTH-008 v4 R4: standing beyond a covered goal with the order held
	bool waitsAtGap = false;         // PTH-009 v2 R2: held for its turn at a gap, the queue ahead moving
	bool turning = false;            // its body still turns toward its way
	float fullTurn = 0;              // steps one whole turn takes it
	bool moved = false;              // its place changed within the last tick, a push by others too
	bool waitsForTraffic = false;    // a friend driving just ahead stops its clocks (switch SupComTrafficWaits)
	bool restClock = false;          // only a unit at rest gives up soon; one that still changes its place goes on (switch SupComRestClock)
	bool operator==(const RouteFacts&) const = default;
};

// a unit in the look-ahead circle: allied with the mover, of a def that can move, not the mover itself
struct AheadUnit {
	UnitId unit = NO_UNIT;
	float speed = 0;                 // elmos per step
};

// Spring.GetUnitReachablePoint
struct FillAnswer {
	Reach verdict = Reach::Undecided;
	bool hasNearest = false;
	float nx = 0, nz = 0;
	bool hasVisited = false;
	float visited = 0;               // squares
	int32_t cost = -1;               // squares filled for it, charged to the budget; -1: visited (or a whole fill)
	// of a fill that found the unit shut in (Fill only, not Probe)
	uint8_t shape = 0;               // TrackPort::Shape
	bool offGrid = false;            // it began on a square the unit does not fit on
	std::vector<int32_t> area;       // the closed area, as cells of State::changes; empty: not known
};

enum class FillKind : uint8_t {
	Order,             // the order's own fill
	Refill,            // a later one
	Drop,              // after the engine dropped a move at once
};

enum class TrackOrderKind : uint8_t {
	InsertMove,        // CMD.INSERT { 0, CMD.MOVE, 0, x, y, z }, CMD.OPT_ALT
	Remove,            // CMD.REMOVE { tag }, 0
};

struct TrackOrder {
	UnitId unit = NO_UNIT;
	TrackOrderKind kind = TrackOrderKind::Remove;
	uint32_t tag = 0;
	float x = 0, y = 0, z = 0;
};

// the engine's numbers, for an order in the trace's form
struct TrackOrderIds {
	int32_t insert = 0;              // CMD.INSERT
	int32_t remove = 0;              // CMD.REMOVE
	int32_t move = 0;                // CMD.MOVE
	uint8_t alt = 0;                 // CMD.OPT_ALT
};
OrderIssue ToIssue(const TrackOrder& order, const TrackOrderIds& ids);

// The engine as the walk asks it. `unit` is always the unit being visited.
class TrackPort {
public:
	virtual ~TrackPort() = default;

	virtual bool Read(UnitId unit, TrackFacts& facts) = 0;             // false: no such unit; it is passed over
	// the three footprint questions (FootprintProbes.h), at the unit's position
	virtual bool InFactory(const TrackFacts& facts) = 0;
	virtual bool BoxedIn(const TrackFacts& facts) = 0;
	virtual bool InsideStructure(const TrackFacts& facts) = 0;
	// the units of AheadUnit's kind in the circle; valid until the next call
	virtual std::span<const AheadUnit> Ahead(UnitId unit, float x, float z, float radius) = 0;
	// whether one of them, not the unit itself, is faster than `over`, where the port knows it beforehand; nullopt: ask Ahead
	virtual std::optional<bool> DrivesKnown(UnitId unit, float x, float z, float radius, float over) { return std::nullopt; }
	virtual FillAnswer Fill(UnitId unit, float gx, float gz, FillKind kind) = 0;
	// Fill's answer, when an earlier fill of this pass found the unit's closed area; false: not known, nothing was filled
	virtual bool FillKnown(UnitId unit, float gx, float gz, FillAnswer& answer) = 0;
	// the fill toward tie point k at (x, z); a replay puts the recorded point there (its trig is not the engine's)
	virtual FillAnswer Probe(UnitId unit, int32_t k, float& x, float& z) = 0;
	// Probe, where only reached and its place count: a point surely out of reach may be answered so without a fill (TrackParams::tiesNearest)
	virtual FillAnswer ProbeTie(UnitId unit, int32_t k, float& x, float& z) { return Probe(unit, k, x, z); }
	// how the footprint lies: 0 the same both ways, 1 its length along z, 2 along x
	virtual uint8_t Shape(UnitId unit) = 0;
	virtual RouteFacts Route(UnitId unit) = 0;
	virtual float GroundHeight(UnitId unit, float x, float z) = 0;
	virtual void SetStopPoint(UnitId unit, float x, float z) = 0;     // rules params ord_stop_x, ord_stop_z
	virtual void Give(const TrackOrder& order) = 0;
	virtual bool FrontTag(UnitId unit, uint32_t& tag) = 0;             // the queue's first entry now; false: empty
	virtual void Failed(UnitId unit, FailReason why) = 0;             // rules param order_failed
};

// fixed for a run, beside TrackParams
struct TrackSettings {
	float mapX = 0, mapZ = 0;        // Game.mapSizeX, Game.mapSizeZ
	bool terrainDeforms = false;     // Game.mapDamage (ord_reach_sched "0" is TrackParams::schedule false)
	bool routeFollow = false;        // true: mod option supcomroutefollow "1" (off by default, owner 2026-11-30)
};

struct TrackStop {
	UnitId unit = NO_UNIT;
	float x = 0, z = 0;
};

// a tracked move after the pass: the first step each timer can end it (NO_STEP: it cannot)
struct TrackDue {
	UnitId unit = NO_UNIT;
	Step stale = NO_STEP;
	Step giveUp = NO_STEP;
};

struct TrackOutput {
	std::vector<UnitId> visited;     // the units of the walk, in order
	std::vector<TrackOrder> orders;  // every order given, in order
	std::vector<TrackStop> stops;    // stop points written, in order
	std::vector<Failure> failed;     // moves ended as completed-with-failure, in order
	std::vector<TrackDue> due;       // every tracked move, ascending unit id
	std::vector<UnitId> missing;     // visited with nothing to read
	std::vector<UnitId> others;      // scratch
	int32_t fillSquares = 0;         // this pass's fills, as charged

	void Clear();
};

// ord_orders.lua gadget:UnitCommand: a ground mover given a move is looked at on the next step
void NoteFresh(State& state, UnitId unit, int32_t defID, Step now);
// a stop ends the unit's move: without this, one to a closed goal stopped within the retry window was taken for one the engine dropped, and
// given again (PROBE-MOVE3-GOROUND-STOP). PARITY: faf-re src/moho/: an order that is not queued
// clears the queue (sim/Sim.cpp:3409-3412); the move task looks at the next command as it ends, and a stop, an instant one, aborts the move
// (unit/tasks/CUnitMoveTask.cpp:330-346, 201-207); the navigator forgets its path and goal and passes on an empty path
// (ai/CAiNavigatorImpl.cpp:1456-1471, ai/CAiNavigatorLand.cpp:533-556), on which the unit brakes (ai/CAiSteeringImpl.cpp:1176-1187)
void NoteStopped(State& state, UnitId unit);
// A remove command names the unit's tracked move, by its tag or by its kind, as CCommandAI::ExecuteRemove reads it: that move is over too. Asked when
// the command arrives and not of the queue: the engine may have dropped the order already, and the next pass would give it again
// (PROBE-MOVE3-GOROUND-REMOVED)
bool RemovesTracked(const State& state, UnitId unit, std::span<const float> named, bool byKind, int32_t moveKind);
// after a pass: moves given before this step have been seen
void DropStaleFresh(State& state, Step now);
// ord_orders.lua GG.Ord.EngineEndsBlocked: the fork's route follower ends this unit's blocked moves. Whether the engine
// has it is learnt from the first unit of such a def that is asked (State::routeEngine).
bool EngineEndsBlocked(State& state, const DefFacts* def, const RouteFacts& route, bool routeFollow);

// the pass: TrackMoves, then the stale fresh entries dropped. `movers`: ORDB's list, or the engine's movers.
void WalkTracking(State& state, const TrackParams& params, const TrackSettings& settings, Step now,
                  std::span<const UnitId> movers, TrackPort& port, TrackOutput& out);

} // namespace KT1::Core::Orders

#endif
