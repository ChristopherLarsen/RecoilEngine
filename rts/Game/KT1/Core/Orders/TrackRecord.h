/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: a move tracking pass as recorded values (LUA-FREE H02): everything WalkTracking asked, per unit, so
// RunTrackStep can run the pass again from State and a TrackInput alone. RecordingPort builds the TrackInput from a
// live pass; the trace bytes are TrackTrace.h. No engine include.
//
// A trace starts before the game's first tracked move (State holds no move at the init).

#ifndef KT1_CORE_ORDERS_TRACK_RECORD_H
#define KT1_CORE_ORDERS_TRACK_RECORD_H

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "TrackStep.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

// what is fixed for a run, beside the config's other values (the Lua's constants are the config's defaults)
struct TrackInit {
	int32_t stepsPerSecond = 0;      // Game.gameSpeed
	int32_t maxUnits = 0;            // Game.maxUnits
	float arrivalRadiusMu = 0;       // CV.move.arrival_radius
	float giveUpS = 0;               // OV.ord.give_up_time
	bool schedule = true;            // false: mod option ord_reach_sched "0"
	bool skipFarOrderFill = true;    // false: mod option ord_fill_far "1"
	bool skipFarRefill = true;       // false: mod option ord_refill_far "1"
	bool fillBudget = true;          // false: mod option ord_fill_budget "0"
	TrackSettings settings;
	TrackOrderIds ids;
	std::vector<uint32_t> defFlags;  // DefFacts::flags by unit def id, 0 .. defCount; the walk reads CanMove, CanFly,
	                                 // Naval and OwnMove
	std::vector<float> values;       // the data layer's track, refill and boxed values (TrackValues); empty: the defaults
};
// the track, refill and boxed members of a config, in their Describe order
std::vector<float> TrackValues(const OrdersConfig& config);
// the config with the recorded values, then the run's values, over it
OrdersConfig TrackConfigOf(const OrdersConfig& base, const TrackInit& init);

// what a run holds beside State
struct TrackRun {
	TrackParams params;              // params.trig is the caller's and is kept over an init
	TrackSettings settings;
	TrackOrderIds ids;
};
// sets the sim rate and fills `run` (a replay that shares State with another part of the family)
void MakeTrackRun(const TrackInit& init, TrackRun& run);
// MakeTrackRun, then `state` sized afresh with the defs' flags
void ApplyTrackInit(const TrackInit& init, State& state, TrackRun& run);

// what happened between the passes, in the order it happened
enum class TrackEventKind : uint8_t {   // Count ends it: the trace refuses a value from there on
	Leave,             // UnitDestroyed: nothing is kept of the unit
	Fresh,             // UnitCommand: a ground mover was given a move
	Mark,              // a blocking change: an immobile unit or blocking feature appeared or went (RS.Mark)
	Stopped,           // UnitCommand: a stop, not queued, or the removal of its move: that move is over, not dropped by the engine
	Count
};

struct TrackEvent {
	TrackEventKind kind = TrackEventKind::Leave;
	UnitId unit = NO_UNIT;           // Leave, Fresh, Stopped
	int32_t defId = 0;               // Fresh
	float x = 0, z = 0;              // Mark
	float radius = 0;                // Mark: BlockRadius
	Step step = NO_STEP;             // Fresh, Mark: the frame of the call-in
};
void ApplyTrackEvent(State& state, const TrackEvent& event);
// ord_orders.lua RS.BlockR: half the longer footprint side, elmos (DefFacts::halfX and halfZ hold the half sides)
float BlockRadius(const DefFacts& def);

// which questions the walk asked of a unit
enum TrackAsked : uint16_t {
	ASKED_FACTORY = 1,
	ASKED_BOXED = 2,
	ASKED_INSIDE = 4,
	ASKED_AHEAD = 8,
	ASKED_FILL = 16,
	ASKED_ROUTE = 32,
	ASKED_HEIGHT = 64,
	ASKED_FRONT = 128,
	ASKED_SHAPE = 256,
	ASKED_KNOWN = 512,
};

struct TrackProbe {
	int32_t k = 0;
	float x = 0, z = 0;              // the point filled toward
	FillAnswer answer;
};

// Everything the walk reads of one unit. A question asked again has the same answer: the pass moves no unit.
struct TrackUnit {
	TrackFacts facts;
	uint16_t asked = 0;              // TrackAsked bits
	bool inFactory = false;
	bool boxed = false;
	bool inside = false;
	std::vector<AheadUnit> ahead;
	FillAnswer fill;                 // a pass fills toward a unit's goal at most once
	std::vector<TrackProbe> probes;  // the tie points filled, in order
	RouteFacts route;
	float groundY = 0;               // at the one move point given
	bool hasFrontTag = false;
	uint32_t frontTag = 0;
	uint8_t shape = 0;
	bool known = false;              // `fill` came from FillKnown
};

struct TrackInput {
	bool hasInit = false;            // the first record: ApplyTrackInit before the events
	TrackInit init;
	Step now = NO_STEP;              // f
	std::vector<TrackEvent> events;  // since the previous pass
	std::vector<UnitId> movers;      // the walk's own list, in its order (TrackStep.h)
	std::vector<TrackUnit> units;    // one per unit read, in any order, no unit twice
};

// Serves a walk from a TrackInput. A question with no recorded answer is answered "nothing" and noted.
class ReplayTrackPort final : public TrackPort {
public:
	explicit ReplayTrackPort(const TrackInput& in);

	bool Read(UnitId unit, TrackFacts& facts) override;
	bool InFactory(const TrackFacts& facts) override;
	bool BoxedIn(const TrackFacts& facts) override;
	bool InsideStructure(const TrackFacts& facts) override;
	std::span<const AheadUnit> Ahead(UnitId unit, float x, float z, float radius) override;
	FillAnswer Fill(UnitId unit, float gx, float gz, FillKind kind) override;
	bool FillKnown(UnitId unit, float gx, float gz, FillAnswer& answer) override;
	FillAnswer Probe(UnitId unit, int32_t k, float& x, float& z) override;
	uint8_t Shape(UnitId unit) override;
	RouteFacts Route(UnitId unit) override;
	float GroundHeight(UnitId unit, float x, float z) override;
	void SetStopPoint(UnitId, float, float) override {}
	void Give(const TrackOrder&) override {}
	bool FrontTag(UnitId unit, uint32_t& tag) override;
	void Failed(UnitId, FailReason) override {}

	// questions asked that the record does not answer, as (unit, TrackAsked bit)
	const std::vector<std::pair<UnitId, uint16_t>>& Unanswered() const { return unanswered; }

private:
	const TrackUnit* Find(UnitId unit) const;
	// the unit's record when it holds the answer, else noted and nullptr
	const TrackUnit* Answer(UnitId unit, uint16_t asked);

	std::vector<const TrackUnit*> byUnit;   // ascending unit id
	std::vector<std::pair<UnitId, uint16_t>> unanswered;
};

// Passes every question to `live` and writes what it was asked and answered into `record`.units (Read starts a unit's
// record). The caller fills record.now, events and movers.
class RecordingTrackPort final : public TrackPort {
public:
	RecordingTrackPort(TrackPort& live, TrackInput& record): live(live), record(record) {}

	bool Read(UnitId unit, TrackFacts& facts) override;
	bool InFactory(const TrackFacts& facts) override;
	bool BoxedIn(const TrackFacts& facts) override;
	bool InsideStructure(const TrackFacts& facts) override;
	std::span<const AheadUnit> Ahead(UnitId unit, float x, float z, float radius) override;
	FillAnswer Fill(UnitId unit, float gx, float gz, FillKind kind) override;
	bool FillKnown(UnitId unit, float gx, float gz, FillAnswer& answer) override;
	FillAnswer Probe(UnitId unit, int32_t k, float& x, float& z) override;
	uint8_t Shape(UnitId unit) override;
	RouteFacts Route(UnitId unit) override;
	float GroundHeight(UnitId unit, float x, float z) override;
	void SetStopPoint(UnitId unit, float x, float z) override { live.SetStopPoint(unit, x, z); }
	void Give(const TrackOrder& order) override { live.Give(order); }
	bool FrontTag(UnitId unit, uint32_t& tag) override;
	void Failed(UnitId unit, FailReason why) override { live.Failed(unit, why); }

private:
	TrackUnit& Of(UnitId unit);      // the unit being visited: the last record

	TrackPort& live;
	TrackInput& record;
};

// init (when sent), events, then the walk from the record. Reads nothing but `state`, `run` and `in`; `out` is
// overwritten. `unanswered` (when given) gets the questions the record did not answer.
void RunTrackStep(State& state, TrackRun& run, const TrackInput& in, TrackOutput& out,
                  std::vector<std::pair<UnitId, uint16_t>>* unanswered = nullptr);

} // namespace KT1::Core::Orders

#endif
