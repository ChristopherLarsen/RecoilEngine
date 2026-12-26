/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: a builder's set-up latency and the arithmetic of one settle's work (ECO-004 to ECO-008, ORD-006 R2),
// as game_eco.lua has it, in its float order. Rates are work per second, `tps` the settles per second. No engine include.

#ifndef KT1_CORE_BUILD_STEPS_WORK_H
#define KT1_CORE_BUILD_STEPS_WORK_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Economy/EconomyTypes.h"

namespace KT1::Core::BuildSteps {

using Core::Economy::Amounts;
using Core::Economy::UnitId;

enum class WorkKind : uint8_t { None, Site, Factory, Feature, Unit, Capture };

// what a builder works on: a new target (or kind) starts the set-up again
struct WorkKey {
	WorkKind kind = WorkKind::None;
	int32_t target = -1;
	bool operator==(const WorkKey& other) const { return kind == other.kind && target == other.target; }
};

// REQ ORD-006 v4 R2: the wait before a kind of work starts; a capture starts at once (PARITY:faf-re CUnitCaptureTask.cpp:314-508)
inline float StartLatency(WorkKind kind, float work, float reclaim) {
	if (kind == WorkKind::Capture) return 0;
	return kind == WorkKind::Feature || kind == WorkKind::Unit ? reclaim : work;
}

// REQ ORD-006 R2: work starts a latency after the builder stands in reach of a new piece of work
class Latency {
public:
	void Init(int32_t maxUnits) { work.assign(static_cast<size_t>(maxUnits), {}); }
	void Forget(UnitId builder) { work[static_cast<size_t>(builder)] = {}; }

	struct Call {
		WorkKey key;
		int32_t now = 0;
		int32_t settleSteps = 1;
		bool moving = false;       // faster than the stand-still speed: the clock restarts, until the work has begun
		bool anySpeed = false;     // a factory's work does not ask whether it stands
		bool immediate = false;    // a command unit, factory, carrier, factory assistant or guard repair waits for nothing
		float latencySteps = 0;    // the kind's own latency
		// DS-000119 (PARITY: the original's build, repair and reclaim tasks wait for the arm to be on target): where the
		// work starts only when the arm has unfolded and turned onto the target
		bool armGated = false;     // the builder has an arm and the work is gated by it (not capture, a factory's assistant, a carrier)
		bool hasBearing = false;   // the target has a place; without one the arm is taken as on target
		bool buildKind = false;    // a new build: the arm folds again after it ends
		float bearing = 0;         // radians, from the hull's heading to the target, -pi to pi
		float unfoldCalls = 0;     // calls the arm takes to unfold; 0: needs none
		float turnPerCall = 0;     // radians the arm turns each call
		float onTarget = 0;        // radians off target still counted on target
	};
	bool Done(UnitId builder, const Call& call);
	// PARITY:faf-re CUnitReclaimTask, CUnitRepairTask, CUnitMobileBuildTask: a paused builder's task stays where it is and
	// goes on at once when the pause ends, so its set-up is not lost. Asked and told once a settle while the pause lasts.
	bool Engaged(UnitId builder, int32_t now, int32_t settleSteps) const;
	void Hold(UnitId builder, int32_t now, int32_t settleSteps) { work[static_cast<size_t>(builder)].last = now + settleSteps; }
	int32_t Since(UnitId builder) const { return work[static_cast<size_t>(builder)].since; }
	bool Unfolded(UnitId builder) const { return work[static_cast<size_t>(builder)].unfolded; }
	float ArmAngle(UnitId builder) const { return work[static_cast<size_t>(builder)].angle; }

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	struct State {
		WorkKey key;
		int32_t since = 0;
		int32_t last = 0;
		// DS-000119: the work arm
		bool unfolded = false;
		bool waiting = false;      // the arm is not on target: the latency has not begun
		bool building = false;     // the last work was a build (the arm folds after it)
		float unfolding = 0;       // calls of unfolding done
		float angle = 0;           // radians off the hull's heading
		int32_t armLast = -1;      // the step the arm last moved on
	};
	bool ArmReady(State& w, const Call& call);
	std::vector<State> work;
};

// REQ ECO-004 R1: the share of a build one settle adds
float BuildPart(float rate, float buildTime, float tps);
// REQ ECO-005 R2, R3: health grows by (max - start) times the share gained; damage is kept
void Advance(float part, float startHealth, float maxHealth, float& health, float& progress);

// REQ ECO-007: one settle's repair, its cost as a share of the unit's cost and the health it restores
struct Repair {
	float costPart = 0;
	float health = 0;
};
Repair RepairStep(float rate, float buildTime, float maxHealth, float costFactor, float tps);
float Repaired(float health, float maxHealth, float gain);   // full exactly, no float remainder left to repair

// a wreck's value when first reclaimed: the feature's maxima, what it holds where it has none
Amounts WreckValue(Amounts maxima, Amounts left);

// what one settle's reclaim of a feature does
struct Taken {
	Amounts gain;              // the army's gain; mass is whole (the caller banks)
	Amounts left;
	float progress = 0;        // the feature's reclaim left, 0 to 1
	bool gone = false;         // used up: destroy it
	bool changed = false;
};
// REQ ECO-008 R1, R2: a wreck is used up in multiplier x max(value) / (factor x rate) seconds, mass and energy evenly
Taken WreckStep(Amounts value, Amounts left, float rate, float factor, float multiplier, float tps);
// a map prop (MAP-001 R3; original Prop.lua): used up in multiplier x max(mass, energy) / (factor x rate) seconds, mass and energy evenly
Taken PropStep(Amounts left, Amounts maxima, float rate, float factor, float multiplier, float tps);
constexpr float PROP_TIME_MULT = 0.5f;   // PARITY: a prop's time is half a wreck's (a wreck carries the original's x2 on top of the prop rule)

// DESIGN (owner 2026-11-25): reclaiming a unit
struct UnitReclaim {
	float step = 0;            // the share of the target one settle takes
};
UnitReclaim UnitReclaimStep(float costMass, float costEnergy, float rate, float factor, float multiplier, float tps);

// what each unfinished target has been paid (a cancel returns it)
class Paid {
public:
	void Init(int32_t maxUnits) { paid.assign(static_cast<size_t>(maxUnits), {}); }
	void Forget(UnitId target) { paid[static_cast<size_t>(target)] = {}; }
	// the first step counts the progress already there as paid
	void Start(UnitId target, Amounts cost, float progress);
	void Add(UnitId target, Amounts cost, float part, float share);
	void Take(UnitId target, Amounts cost, float part);       // a reclaim of the unfinished target gives it back
	bool Of(UnitId target, Amounts& out) const;

private:
	friend struct SaveAccess;   // a saved game (BuildStepsSave.h)
	struct Entry {
		Amounts amounts;
		bool set = false;
	};
	std::vector<Entry> paid;
};

} // namespace KT1::Core::BuildSteps

#endif
