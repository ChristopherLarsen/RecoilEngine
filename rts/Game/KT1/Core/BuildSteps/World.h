/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: what the walk is told and asks (LUA-FREE step S18). Values and def facts are handed in; World is
// everything it reads from the game and writes to it, in the order the walk reaches it, so a trace can answer the same
// reads again (Replay.h). Unit, feature, team and def ids; float as the Lua's numbers. No engine include.

#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyTypes.h"
#include "Game/KT1/Core/Placement/DepositCells.h"

namespace KT1::Core::BuildSteps {

using Core::Economy::Amounts;
using Core::Economy::UnitId;

constexpr int32_t NONE = -1;
constexpr int GUARDS = 3;      // DESIGN: the orders of a queue read for a guard, as game_eco.lua reads them

// the active values, as the Lua that still runs holds them (a test's fixture may change them between steps)
struct Values {
	int32_t settleSteps = 1;       // DESIGN: set by the adapter from the settle period
	int32_t stepsPerSecond = 1;    // DESIGN: set from the sim rate
	float settlesPerSecond = 1;    // DESIGN: set from the two above
	float startHealth = 0;         // REQ ECO-005 R1
	float reclaimFactor = 0;       // REQ ECO-008 R1
	float captureFactor = 0;       // REQ ECO-010 R1
	float repairFactor = 0;        // REQ ECO-007 R2
	float unitReclaimFactor = 0;   // PLACEHOLDER: from the data (ECON-questions Q1)
	float unitReclaimMult = 1;     // DESIGN: neutral
	float wreckMult = 1;           // DESIGN: neutral when the data has none
	float workLatency = 0;         // REQ ORD-006 R2, in steps
	float reclaimLatency = 0;      // REQ ORD-006 R2, in steps
	int32_t captureGrace = 0;      // PLACEHOLDER (REQ ECO-010 R4), steps
	int32_t exitWait = 0;          // DESIGN: steps before a factory shows it waits for its exit
	float animSteps = 0;           // the finish animation, whole steps
	float checkS = 0;              // REQ ECO-012 R3: between clearance checks
	float restartS = 0;            // REQ ECO-012 R3
	float clearAirS = 0;           // REQ ECO-012 R3 (c)
	float padFree = 0;             // DESIGN: clearance as a share of the footprint side, where the def gives none
	float cell = 1;                // PLACEHOLDER: the build cell, elmos
	float idealStartS = -1;        // REQ ECO-012 v13 R3c: start-up before the ideal motion; below 0: clearance measured on the unit
	float armTurn = 0;             // DS-000119 (REQ ORD-006 v4 R2): the work arm's turn rate, radians per second; 0: no arm gate
	float armOnTarget = 0;         // DS-000119: radians off target still on target
	float armRefTick = 0;          // DS-000119: seconds of one reference tick, for the defs' unfold ticks

	template<class S> void Visit(S&& s) {
		s(settleSteps); s(stepsPerSecond); s(settlesPerSecond); s(startHealth); s(reclaimFactor); s(captureFactor);
		s(repairFactor); s(unitReclaimFactor); s(unitReclaimMult); s(wreckMult); s(workLatency); s(reclaimLatency);
		s(captureGrace); s(exitWait); s(animSteps); s(checkS); s(restartS); s(clearAirS); s(padFree); s(cell); s(idealStartS); s(armTurn); s(armOnTarget); s(armRefTick);
	}
};

// what a unit def says, read once
struct DefFacts {
	float buildSpeed = 0;
	float buildDistance = 0;
	float buildTime = 0;
	float metal = 0;               // cost
	float energy = 0;
	float padFree = 0;             // eco_pad_free_fraction
	float extraHold = 0;           // eco_extra_hold, seconds
	float clearDistance = 0;       // eco_clear_distance, map units
	float rolloff = 0;             // eco_rolloff, seconds
	float maxSpeed = 0;            // ud.speed, elmos per second
	float accel = 0;               // ud.maxAcc, elmos per second squared
	float reclaimMult = 0;         // reclaim_time_mult
	float armUnfold = 0;           // DS-000119: work_arm_unfold_ticks, reference ticks the work arm takes to unfold
	int32_t xsize = 0;
	int32_t zsize = 0;
	float side = 0;                // the body's larger side, elmos (Core/Common/Reach.h BodySide)
	bool builder = false;          // ud.isBuilder with a build speed
	bool factory = false;          // ud.isFactory or customParams.plant
	bool command = false;          // customParams.command_unit
	bool canFly = false;
	bool capturable = false;
	bool reclaimable = false;      // the unit data's flag (REQ ECO-019 v2 R1)
	bool needsPoint = false;       // goes on a mass deposit
	bool needsHydrocarbon = false; // goes on a hydrocarbon deposit
	bool fine = false;             // the 8-elmo build grid
	bool hasGap = false;           // eco_fac_gap given
	bool hasPad = false;           // eco_pad_free_fraction given
	bool hasClear = false;
	bool hasReclaimMult = false;
	bool hasArm = false;           // DS-000119: work_arm_unfold_ticks given: the unit's work waits for its arm

	bool Gap() const { return hasGap || hasPad; }   // the factory holds until its unit is clear
	template<class S> void Visit(S&& s) {
		s(buildSpeed); s(buildDistance); s(buildTime); s(metal); s(energy); s(padFree); s(extraHold); s(clearDistance);
		s(rolloff); s(reclaimMult); s(armUnfold); s(xsize); s(zsize); s(side); s(builder); s(factory); s(command); s(canFly); s(capturable);
		s(reclaimable); s(needsPoint); s(needsHydrocarbon); s(fine); s(hasGap); s(hasPad); s(hasClear); s(hasReclaimMult); s(hasArm);
	}
};

// what only other Lua knows, handed in before a settle
struct Facts {
	std::vector<UnitId> refused;           // GG.Ord.Refused this step
	std::vector<UnitId> guardRepair;       // GG.Ord.guardRepair
	std::vector<UnitId> carriers;          // GG.SpcCargo.IsCarrier
	std::vector<UnitId> frozen;            // GG.Tech.Frozen
	std::vector<std::pair<int32_t, float>> fixed;   // GG.FixedBuild: team, seconds (a development gadget's)
	std::vector<std::pair<int32_t, float>> quick;   // God Mode: team, seconds a build takes at its normal cost
};

struct UnitFacts {
	bool exists = false;
	bool dead = false;
	bool beingBuilt = false;
	int32_t def = NONE;
	int32_t team = NONE;
	int32_t facing = 0;
	float health = 0;
	float maxHealth = 0;
	float progress = 0;            // build progress
	bool noCapture = false, noReclaim = false;   // PARITY:02-086 per-instance script vetoes
	float regenPerSecond = 0;      // DS-000118: self-heal a reclaim has to out-drain
	bool airborne = false;         // DS-000163: an aircraft in the air

	template<class S> void Visit(S&& s) {
		s(exists); s(dead); s(beingBuilt); s(def); s(team); s(facing); s(health); s(maxHealth); s(progress); s(regenPerSecond);
	}
};

struct ShieldWork {
	float room = 0, perWork = 0;
	template<class S> void Visit(S&& s) { s(room); s(perWork); }
};

// DS-000167: what a repair may still put in the tank, and the tank's own refuelling speed; fuel is counted in seconds
struct FuelWork {
	float room = 0, perSecond = 0;
	template<class S> void Visit(S&& s) { s(room); s(perSecond); }
};

struct CaptureCargo {
	std::vector<int32_t> defs;
	template<class S> void Visit(S&& s) { s.List(defs); }
};

// DS-000045: a captured transport's cargo, taken off before the transport is destroyed and put aboard its successor
// (PARITY:faf-re Sim::TransferUnit moves stored and attached cargo with the transport; Unit.lua OnCaptured first kills
// the cargo that cannot be captured)
struct HeldCargo {
	std::vector<UnitId> aboard;    // carried by the transport, now the captor's
	std::vector<int32_t> pieces;   // the piece each one rode on
	std::vector<UnitId> stored;    // aircraft stored inside a carrier, now the captor's (none since CargoSurvivesCapture)
	bool Empty() const { return aboard.empty() && stored.empty(); }
};

// PARITY:fa-lua Unit.lua OnCaptured, OnStorageChange: a carrier's stored aircraft cannot be captured while stored, so they
// die with its capture; cargo riding outside goes to the captor when its own kind can be captured
inline bool CargoSurvivesCapture(bool capturable, bool stored) { return capturable && !stored; }

struct Place {
	float x = 0;
	float y = 0;
	float z = 0;
	float speed = 0;
	float radius = 0;
	float fx = 0;                  // DS-000119: the hull's front direction on the ground (zero: unknown)
	float fz = 0;

	template<class S> void Visit(S&& s) { s(x); s(y); s(z); s(speed); s(radius); s(fx); s(fz); }
};

// the guard orders among the first orders of a queue, in order
struct Guards {
	int32_t count = 0;
	std::array<int32_t, GUARDS> target{};

	template<class S> void Visit(S&& s) {
		s(count);
		for (int32_t& t : target) s(t);
	}
};

// the first order of a unit's own queue, a pause in front of it left out
struct CommandFacts {
	bool any = false;
	bool reclaim = false;
	bool internal = false;
	int32_t params = 0;
	float first = 0;               // the first parameter
	bool patrol = false;           // a patrol order is in the queue (REQ ORD-004 v6 R5: patrol reclaims enemy units)
	bool guard = false;            // a guard order is in the queue: an internal step ahead of it is the guard's help

	template<class S> void Visit(S&& s) { s(any); s(reclaim); s(internal); s(params); s(first); s(patrol); s(guard); }
};

struct FeatureFacts {
	bool exists = false;
	bool prop = false;             // a map prop (customParams.prop_class), not a wreck
	Amounts left;
	Amounts maxima;
	float x = 0;                   // DS-000119: where it lies (the work arm turns toward it)
	float z = 0;

	template<class S> void Visit(S&& s) { s(exists); s(prop); s(left.m); s(left.e); s(maxima.m); s(maxima.e); s(x); s(z); }
};

// a unit near a deposit
struct NearUnit {
	int32_t def = NONE;
	bool dead = false;
	float x = 0;
	float z = 0;

	template<class S> void Visit(S&& s) { s(def); s(dead); s(x); s(z); }
};

// the [ROLL] line of a unit seen clear of its factory
struct RollLine {
	UnitId factory = NONE;
	UnitId unit = NONE;
	float releaseToClear = 0;      // seconds
	float clearDistance = 0;
	float travelled = 0;
	float checkS = 0;
	float extraS = 0;
	float restartS = 0;
};

// rules params the walk keeps
enum class Param : uint8_t { HoldReason, WorkPct, ReclaimFull, ReclaimFullTeam, ReclaimRateM, ReclaimTotalM, ReclaimRateE,
	ReclaimTotalE };

// columns (BuildStepsColumns.h names them), as the walk computes them
enum class Column : uint8_t { WorkTarget, WorkSince, WorkPart, HoldReason, WorkPct, BuildProgress, Health, Paid,
	CaptureProgress, CaptureTeam, Captured, ReclaimLeft, RolloffStep, AllowAnswer };
constexpr std::array<const char*, 14> COLUMN_NAMES = {"work_target", "work_since", "work_part", "hold_reason",   // KT1 lint: allow number-label the number of columns
	"work_pct", "build_progress", "health", "paid", "capture_progress", "capture_team", "captured", "reclaim_left",
	"rolloff_step", "allow_answer"};

class World {
public:
	virtual ~World() = default;

	virtual UnitFacts Unit(UnitId unit) = 0;
	virtual CaptureCargo CargoOf(UnitId) { return {}; }
	virtual HeldCargo HoldCargo(UnitId /*transport*/, int32_t /*team*/) { return {}; }   // DS-000045: before Destroy
	virtual void BoardCargo(UnitId /*successor*/, const HeldCargo& /*held*/) {}          // DS-000045: after Create
	virtual bool Allied(int32_t team, int32_t other) { return team == other; }
	virtual Place Where(UnitId unit) = 0;
	virtual UnitId Building(UnitId unit) = 0;          // what a builder or factory builds now; NONE
	virtual bool Paused(UnitId unit) = 0;              // REQ ORD-008 R2: a WAIT in front
	virtual bool Queued(UnitId factory) = 0;           // a factory with a build queue
	virtual bool HasOrders(UnitId unit) = 0;
	virtual Guards GuardsOf(UnitId unit) = 0;
	virtual CommandFacts Order(UnitId unit) = 0;
	virtual FeatureFacts Feature(int32_t feature) = 0;
	virtual Amounts Stored(int32_t team) = 0;
	virtual Amounts Storage(int32_t team) = 0;
	virtual float TeamValue(int32_t team, Param param) = 0;
	virtual void Near(const Core::Placement::Rect& rect, std::vector<NearUnit>& out) = 0;

	virtual ShieldWork ShieldOf(UnitId) { return {}; }
	virtual void RepairShield(UnitId, float) {}
	virtual FuelWork FuelOf(UnitId) { return {}; }
	// the target's running upgrade counts this builder's rate: none is left for a repair of it
	virtual bool HelpsUpgrade(UnitId /*builder*/, UnitId /*target*/) { return false; }
	virtual void Refuel(UnitId, float /*seconds*/) {}                        // held at a full tank
	virtual void SetHealth(UnitId unit, float health) = 0;                   // held at the maximum
	virtual void SetBuild(UnitId unit, float health, float progress) = 0;    // health first; 1 finishes the unit
	virtual void SetMaxHealth(UnitId unit, float health) = 0;
	virtual void SetCapture(UnitId unit, float progress) = 0;
	virtual void Destroy(UnitId unit) = 0;                                   // taken away: no death sequence
	// Display only, while the successful reclaim still has both live endpoints.
	virtual void ReclaimCue(UnitId, int32_t, bool) {}
	virtual void DestroyReclaimed(UnitId unit) { Destroy(unit); }            // the same, and others are told it was reclaimed
	virtual UnitId Create(int32_t def, const Place& place, int32_t facing, int32_t team) = 0;   // NONE: refused
	virtual bool MayCreate(int32_t /*def*/, int32_t /*team*/) { return true; }   // 02-074: the unit cap, asked before a capture destroys its target
	virtual void DestroyFeature(int32_t feature) = 0;
	virtual void SetFeature(int32_t feature, Amounts left, float progress, Amounts maxima) = 0;
	virtual Amounts BuildFactors(UnitId) { return {1, 1}; }   // REQ ECO-014: adjacency at request time
	virtual void Request(int32_t team, Amounts amount, UnitId unit, uint32_t tag) = 0;   // an economy request
	virtual void Gain(int32_t team, Amounts amount) = 0;                     // reclaim income of this settle
	virtual void EndCapture(UnitId /*captor*/, UnitId /*target*/) {}   // DS-000093: a refused transfer finishes the captor's order
	virtual void ReclaimOrder(UnitId builder, int32_t feature) = 0;          // in front of the queue
	virtual void Reclaimed(UnitId /*builder*/, float /*metal*/, float /*energy*/) {}   // leaf 18-179: what this unit has taken
	virtual void UnitValue(UnitId unit, Param param, float value) = 0;       // allied; a unit that is gone: nothing
	virtual void SetTeamValue(int32_t team, Param param, float value, bool allied) = 0;
	virtual void Rolled(const RollLine& line) = 0;
	virtual void Note(Column column, int32_t id, int32_t index, float value) = 0;   // computed: for the trace
};

} // namespace KT1::Core::BuildSteps
