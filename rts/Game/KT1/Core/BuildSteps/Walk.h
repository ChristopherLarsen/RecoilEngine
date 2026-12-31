/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the walk of game_eco.lua that is not the settlement (LUA-FREE step S18): start health, factory
// holds and roll-off, build and repair requests, feature and unit reclaim, capture, the Allow call-ins and what each
// unfinished target has been paid. Units, builders and targets are visited in ascending id. No engine include.
//
//   Apply(input) for every change between calls (a change made during a World write is applied there too);
//   Step(now, world, pending) each step before the economy's settle: true: the caller does `pending` and calls again;
//   Grant(tag, share, now, world) for each request the economy grants.

#pragma once

#include <map>
#include <span>
#include <utility>
#include <vector>

#include "Game/KT1/Core/BuildSteps/Capture.h"
#include "Game/KT1/Core/BuildSteps/Rolloff.h"
#include "Game/KT1/Core/BuildSteps/Work.h"
#include "Game/KT1/Core/BuildSteps/World.h"
#include "Game/KT1/Core/Common/SortedIdList.h"

namespace KT1::Core::BuildSteps {

// why a factory, or a builder assisting it, makes no progress (GG.Eco.HOLD)
enum Hold : int8_t { FREE = 0, LEAVING = 1, PAUSED = 2, TECH = 3 };

// what the caller does before the walk goes on
enum class Await : uint8_t {
	Shields,       // the shield top-up's requests (PROJ, Lua)
	Capture,       // a: a unit about to be captured (read what carries over, mark it removed)
	Captured,      // a: the old unit, b: its successor or NONE
	Remove,        // a: an unfinished unit about to be reclaimed away (no wreck, no blast)
	Reclaimed,     // a: a finished unit about to be reclaimed away (a death without overkill, no blast)
	Wrecks         // the wrecks of the units in PendingWrecks (input WreckMade)
};

struct Pending {
	Await kind = Await::Shields;
	UnitId a = NONE;
	UnitId b = NONE;
};

enum class EventKind : uint8_t { Built, Reclaimed, Captured, UnitReclaimed };

struct Event {
	EventKind kind = EventKind::Built;
	int32_t unit = NONE;       // built, the captured (old) unit, the reclaimed unit or feature
	int32_t other = NONE;      // the factory, the successor, or the builder
	int32_t team = NONE;       // the capturing army
	bool finished = false;     // a reclaimed unit that was complete
	int32_t step = 0;
};

enum class Op : uint8_t { Created, Existing, Finished, Destroyed, Given, BuildSpeed, BuiltBy, ReclaimStep, FeatureStep,
	CaptureStep, ForgetPaid, WreckMult, WreckMade, PairHold, IdealClear, Values, Facts, Points, HydroPoints,
	CheatFixed,   // other = team, value = seconds (<= 0 clears); 27-015 instant free build
	StationWork };   // SPC-008: other = target, on = feature, value = live drone share, for this settle

// one change from outside; only the fields its op names are used
struct Input {
	Core::BuildSteps::Op op = Core::BuildSteps::Op::Destroyed;
	UnitId unit = NONE;            // WreckMult: the feature. PairHold: the factory's def. IdealClear: the def
	int32_t other = NONE;          // Created: the builder. BuiltBy: the factory. a step: its target. WreckMade: the feature
	int32_t def = NONE;            // Created, Existing: the unit's. PairHold: the built unit's
	int32_t otherDef = NONE;       // Created: the builder's
	int32_t now = 0;               // Created
	float value = 0;               // BuildSpeed, WreckMult, PairHold, IdealClear
	bool on = false;               // Created: starting health already applied. WreckMult: given. WreckMade: a wreck was made
	Core::BuildSteps::Values values;
	Core::BuildSteps::Facts facts;
	std::vector<Core::Placement::Deposit> points;   // Points: the mass points; HydroPoints: the hydrocarbon spots
};

// an order or a start the Allow call-ins judge
struct CommandAsk {
	UnitId unit = NONE;
	int32_t command = 0;
	bool queued = false;           // shift or internal: a captor keeps its work
	int32_t params = 0;
	std::array<float, 4> p{};
};

struct CreationAsk {
	int32_t def = NONE;
	bool placed = false;           // a position was given
	float x = 0;
	float z = 0;
	int32_t facing = 0;
};

// the engine's command ids the Allow call-ins look for
struct CommandIds {
	int32_t capture = 0;
};

class Walk {
public:
	void Init(int32_t maxUnits, int32_t teams, const Values& values, std::vector<DefFacts> defs, CommandIds commands);
	void Apply(const Input& in);

	bool Step(int32_t now, World& world, Pending& out);
	void Grant(uint32_t tag, float share, int32_t now, World& world);
	bool AllowCommand(const CommandAsk& ask, World& world);
	bool AllowCreation(const CreationAsk& ask, World& world);

	const Core::BuildSteps::Values& ActiveValues() const { return values; }
	float PendingShield(UnitId unit) const {
		const auto it = shieldAsked.find(unit);
		return it == shieldAsked.end() ? 0.0f : it->second;
	}
	bool FixedTime(int32_t team) const {
		return team >= 0 && static_cast<size_t>(team) < teams.size() && teams[static_cast<size_t>(team)].isFixed;
	}
	bool Working(UnitId builder, int32_t now, int32_t& target, bool& feature) const;   // a step in the last settle
	UnitId BuiltBy(UnitId target) const;               // the factory building it; NONE
	UnitId PadWatch(UnitId factory) const { return rolloff.Watching(factory); }   // Rolloff::Watching
	void BuiltTargets(std::vector<UnitId>& out) const;
	bool PaidOf(UnitId target, Amounts& out) const;
	Hold HoldOf(UnitId unit) const { return Valid(unit) ? At(unit).holdNow : FREE; }
	bool CaptureProgress(UnitId target, float& out) const;
	bool WreckMult(int32_t feature, float& out) const;
	void PendingWrecks(std::vector<UnitId>& out) const;
	std::span<const Event> Events() const { return events; }   // since the current step began
	std::span<const Event> Drain();                    // those not handed out yet

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	enum class Stage : uint8_t { Idle, AfterBuild, UnitReclaim, UnitDestroy, Wrecks, CaptureSettle, CaptureDestroy,
		CaptureCarry };
	enum class JobKind : uint8_t { Build, Repair, Capture, CaptureGroup, CaptureOwn };
	struct Job {
		JobKind kind = JobKind::Build;
		UnitId builder = NONE;
		UnitId target = NONE;
		float part = 0;            // build: progress asked. repair: shield gain. capture: the step
		float gain = 0;            // repair: health asked. capture group: advance to fund
		Amounts cost;              // build: the target's. capture group: fraction of target energy requested. repair: m, seconds of fuel
	};
	struct Unit {
		float rate = 0;            // build work per second
		float wreckRate = 0;       // REQ ECO-008 v4 R1: build rate when work on the current wreck started
		int32_t exitSince = -1;    // the step a factory's wait for its exit began; below 0: none
		UnitId builtBy = NONE;
		int32_t fixedStep = -1;
		int32_t workedStep = 0;
		int32_t workedTarget = NONE;
		int32_t workSeen = -1;
		int16_t workSent = -1;     // per cent written; below 0: nothing (a whole job)
		Hold holdNow = FREE;       // this settle's
		Hold holdSent = FREE;      // as written; FREE: none shown
		bool builder = false;
		bool workedFeature = false;
		bool worked = false;
		bool fullNow = false;
		bool fullSent = false;
		bool refused = false;
		bool guardRepair = false;
		bool carrier = false;
		bool frozen = false;
		int32_t def = NONE;        // a builder's, as last read (a def never changes)
		int32_t reclaimStep = NONE;   // the feature the engine asked about since the last settle (in reclaimers)
		int32_t captureStep = NONE;   // the unit it asked to capture (in captors)
		bool operator==(const Unit&) const = default;
	};
	struct Team {
		float gain = 0;
		float gainE = 0;
		float total = 0;
		float totalE = 0;
		float fixed = 0;           // fixed-time seconds; 0: none
		float quick = 0;           // God Mode: seconds a build takes, paid; 0: the rules. Handed in before each settle, so not saved
		int32_t full = 0;
		int32_t fullSent = 0;
		bool hasGain = false;
		bool hasGainE = false;
		bool isFixed = false;
	};
	struct Wreck {
		bool made = false;         // answered
		int32_t feature = NONE;
	};
	struct StationJob {
		UnitId site = NONE;
		float share = 1;
	};
	float StationShare(UnitId builder) const {
		const auto it = stationJobs.find(builder);
		return it == stationJobs.end() ? 1.0f : it->second.share;
	}

	bool Valid(UnitId unit) const { return unit >= 0 && static_cast<size_t>(unit) < units.size(); }
	Unit& At(UnitId unit) { return units[static_cast<size_t>(unit)]; }
	const Unit& At(UnitId unit) const { return units[static_cast<size_t>(unit)]; }
	bool ValidDef(int32_t def) const { return def >= 0 && static_cast<size_t>(def) < defs.size(); }
	const DefFacts& Def(int32_t def) const;
	int32_t DefOfBuilder(UnitId unit, World& world);
	Team& TeamAt(int32_t team);
	RolloffTimes Times() const;
	void Created(const Input& in);
	void Destroyed(UnitId unit);
	void TakeFacts(const Core::BuildSteps::Facts& facts);
	void Push(Event event);

	void SetHold(UnitId unit, Hold hold);
	// the maker's hold as its assistants show it: a pause is the maker's own (DS-000164)
	Hold SharedHold(UnitId maker) const { return HoldOf(maker) == PAUSED ? FREE : HoldOf(maker); }
	void StartHealth(World& world);
	void BeginSettle();
	// WalkBuild.cpp
	void HoldWalk(int32_t now, World& world);
	void FinishWalk(int32_t now, World& world);
	Hold HoldReason(UnitId factory, int32_t now, World& world);
	bool Holding(UnitId factory, int32_t now, World& world);
	void BuildWalk(int32_t now, World& world);
	void BuildOne(UnitId builder, int32_t now, World& world);
	void WorkOn(UnitId builder, UnitId target, WorkKey key, bool viaFactory, int32_t now, World& world);
	UnitId GuardedFactory(UnitId builder, int32_t now, World& world);
	struct Aim {
		bool has = false;          // the target has a place
		float x = 0;
		float z = 0;
	};
	bool SetupDone(UnitId builder, WorkKey key, bool anySpeed, int32_t now, World& world, const Aim& aim);
	bool SetupDone(UnitId builder, WorkKey key, bool anySpeed, int32_t now, World& world) {
		return SetupDone(builder, key, anySpeed, now, world, Aim{});
	}
	void MarkWorking(UnitId builder, int32_t now, int32_t target, bool feature, World& world);
	void Ask(int32_t team, Amounts amount, UnitId unit, const Job& job, World& world);
	void Advance(UnitId target, float part, int32_t now, World& world);
	void Release(UnitId factory, UnitId target, int32_t now, World& world);
	float ExtraFor(int32_t factoryDef, int32_t unitDef) const;
	void WorkShare(UnitId builder, float share, int32_t now, World& world);
	// WalkReclaim.cpp
	void FeatureWalk(int32_t now, World& world);
	bool ReclaimWreck(UnitId builder, int32_t feature, const FeatureFacts& f, int32_t now, World& world);
	bool ReclaimProp(UnitId builder, int32_t feature, const FeatureFacts& f, int32_t now, World& world);
	void Full(UnitId builder, int32_t team);
	void AddGain(int32_t team, float amount);
	void AddGainE(int32_t team, float amount);
	void BeginUnitReclaim();
	bool NextUnitReclaim(int32_t now, World& world, Pending& out);
	bool UnitReclaimOne(UnitId builder, UnitId target, int32_t now, World& world, Pending& out);
	bool ReclaimAllowed(UnitId builder, UnitId target, const UnitFacts& facts, World& world, bool& ends);   // ends: it may take the last of a finished unit
	bool BeingBuilt(UnitId target, int32_t now) const;
	void UnitDestroy(int32_t now, World& world);
	void GiveWreckOrders(World& world);
	void Readouts(int32_t now, World& world);
	void TeamReadouts(int32_t now, World& world);
	// WalkCapture.cpp
	void BeginCaptureSettle();
	bool NextCapture(int32_t now, World& world, Pending& out);
	void CaptureDestroy(World& world, Pending& out);
	void CaptureCarry(int32_t now, World& world);
	void CaptureWalk(int32_t now, World& world);
	void GiveGains(World& world);
	void DropCaptor(UnitId captor, UnitId target, World& world);
	bool PointFree(int32_t def, float x, float z, int32_t facing, World& world);
	bool PointTaken(const Core::Placement::Deposit& point, bool hydrocarbon, World& world);

	Core::BuildSteps::Values values;
	std::vector<DefFacts> defs;
	CommandIds commands;
	std::vector<Unit> units;
	std::vector<Team> teams;
	Core::SortedIdList builders;
	Core::SortedIdList reclaimers;                 // builders with a feature step
	Core::SortedIdList captors;                    // builders with a capture step
	Core::SortedIdList newUnits;
	Core::SortedIdList holding;                    // units with a hold this settle
	Core::SortedIdList full;                       // reclaimers a full store stops this settle
	Core::SortedIdList shownHold;                  // units whose rules params are shown
	Core::SortedIdList shownWork;
	Core::SortedIdList shownFull;
	Core::SortedIdList finishing;                  // factory-built units paid in full last settle, not yet finished
	Latency latency;
	Rolloff rolloff;
	Paid paid;
	Core::BuildSteps::Capture capture;
	std::map<UnitId, UnitId> unitReclaim;          // builder -> unit
	std::map<UnitId, std::vector<UnitId>> toWreck; // reclaimed unit -> builders to send on to its wreck
	std::map<UnitId, Wreck> wrecks;                // the answers about toWreck's units
	std::map<int32_t, Amounts> wreckValue;         // feature -> its value when first reclaimed
	std::map<int32_t, float> wreckMult;            // feature -> its time multiplier (GG.Eco.wreckMult)
	std::map<std::pair<int32_t, int32_t>, float> pairHold;   // factory def, unit def -> seconds
	std::map<int32_t, float> idealClear;           // unit def -> seconds
	std::vector<Core::Placement::Deposit> points;
	std::vector<Core::Placement::Deposit> hydroPoints;
	std::vector<Job> jobs;                         // this settle's requests, by tag
	std::vector<Event> events;

	// the settle under way
	Stage stage = Stage::Idle;
	std::vector<UnitId> walk;                      // scratch: the ids of the walk under way
	std::vector<UnitId> captorList;                // scratch: one capture target's captors
	std::map<UnitId, float> shieldAsked;           // scratch: help reserved for the same shield this settle
	std::vector<float> proposed;                   // scratch: progress or health after earlier builders' requests
	std::map<UnitId, StationJob> stationJobs;       // scratch: idle stations' auto work, from this settle's scan
	std::vector<NearUnit> nearby;                  // scratch
	size_t cursor = 0;
	UnitId waiting = NONE;                         // the unit a pause is about
	UnitId waitingBuilder = NONE;
	UnitId successor = NONE;
	int32_t waitingTeam = NONE;
	bool waitingFinished = false;
	size_t drained = 0;                            // events handed out
	float oldHealth = 0;
	float oldMaxHealth = 0;
};

} // namespace KT1::Core::BuildSteps
