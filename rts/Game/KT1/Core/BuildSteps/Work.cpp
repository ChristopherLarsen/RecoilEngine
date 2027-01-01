/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: see Work.h. Each expression keeps game_eco.lua's order of operations.

#include "Work.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::BuildSteps {

namespace {

constexpr float NOTHING = 1e-9f;     // DESIGN: the Lua's "none left" bound for a value, in the original's amounts
constexpr float USED_UP = 1e-6f;     // DESIGN: the Lua's "used up" bound, in the original's amounts (and for health)

// PARITY: the original's reclaim time follows the larger of mass and energy, so they are compared in its amounts (EcoScale.h)
float Larger(float mass, float energy) { return std::max(Eco().MassOut(mass), Eco().EnergyOut(energy)); }
bool UsedUp(float mass, float energy) { return mass <= Eco().Mass(USED_UP) && energy <= Eco().Energy(USED_UP); }

} // namespace

namespace {
float Wrap(float a) {
	constexpr float PI = 3.14159265358979f;
	while (a > PI) a -= 2 * PI;
	while (a < -PI) a += 2 * PI;
	return a;
}
} // namespace

// DS-000119: one call moves the arm once. A folded arm unfolds first (it does not turn meanwhile), then turns toward the
// target at its rate; on target is within the tolerance. A call that finds the arm on target is the first ready.
bool Latency::ArmReady(State& w, const Call& call) {
	if (!w.unfolded && call.unfoldCalls <= 0) w.unfolded = true;   // an arm that does not fold is open
	const float off = call.hasBearing ? Wrap(call.bearing - w.angle) : 0.0f;
	const bool ready = w.unfolded && std::fabs(off) <= call.onTarget;
	if (w.armLast == call.now) return ready;   // moved already this step
	w.armLast = call.now;
	if (!w.unfolded) {
		w.unfolding += 1;
		if (w.unfolding >= call.unfoldCalls) { w.unfolded = true; w.unfolding = 0; }
		return false;
	}
	// BP3b: on target it goes on following, for the look; once the work has begun Done asks the arm no more
	if (off != 0) w.angle = std::fabs(off) <= call.turnPerCall ? call.bearing : Wrap(w.angle + (off > 0 ? call.turnPerCall : -call.turnPerCall));
	return ready;
}

// a capture keeps its own grace time (Capture.h)
bool Latency::Engaged(UnitId builder, int32_t now, int32_t settleSteps) const {
	const State& w = work[static_cast<size_t>(builder)];
	return w.key.kind != WorkKind::None && w.key.kind != WorkKind::Capture && w.last >= now - settleSteps - 1;
}

bool Latency::Done(UnitId builder, const Call& call) {
	State& w = work[static_cast<size_t>(builder)];
	const bool gap = w.last < call.now - call.settleSteps - 1;
	// PARITY:faf-re CUnitMobileBuildTask.cpp:631-700, CUnitRepairTask.cpp:480-560: a standstill is asked for before the start only. Work that
	// has begun goes on when the builder is moved, as by others that come to the same site (ECO-006 R6: the rate never falls)
	const bool begun = w.key.kind != WorkKind::None && w.key == call.key && !gap && !w.waiting && w.last >= w.since
		&& (call.immediate || static_cast<float>(w.last - w.since) >= call.latencySteps);
	const bool moving = !call.anySpeed && call.moving && !begun;
	if (call.armGated) {
		// a build's arm folds when the build ends or the builder idles; an idle arm turns back ahead
		if (gap) w.angle = 0;
		if (w.building && (gap || !(w.key == call.key))) w.unfolded = false;
	}
	const bool fresh = w.key.kind == WorkKind::None || !(w.key == call.key) || gap || moving;
	if (fresh) {
		w.key = call.key;
		// REQ ORD-006 v3 R2 (case D): the latency counts from the builder's stop. A builder still moving on this
		// settle stands on the next settle at the earliest, so its clock starts there, not on this moving settle
		// (that started the work a settle early: 0.20 to 0.27 s after arrival instead of 0.3 s)
		w.since = moving ? call.now + call.settleSteps : call.now;
	}
	if (call.armGated) {
		// PARITY:faf-re CUnitMobileBuildTask.cpp:631 against 681-690, CUnitRepairTask.cpp:545 against 565, CUnitReclaimTask.cpp:645
		// against 685: the arm gates only the start. Once the work goes on, an arm off its target neither stops nor restarts it
		if (!ArmReady(w, call) && !(begun && !fresh && w.unfolded)) {
			w.waiting = true;
			w.last = call.now;
			return false;
		}
		if (w.waiting) { w.waiting = false; w.since = std::max(w.since, call.now); }
		w.building = call.buildKind;
	}
	w.last = call.now;
	if (call.immediate) return true;
	return static_cast<float>(call.now - w.since) >= call.latencySteps;
}

float BuildPart(float rate, float buildTime, float tps) { return rate / buildTime / tps; }

void Advance(float part, float startHealth, float maxHealth, float& health, float& progress) {
	const float next = std::min(1.0f, progress + part);
	health = std::min(maxHealth, health + (maxHealth - startHealth) * (next - progress));
	progress = next;
}

Repair RepairStep(float rate, float buildTime, float maxHealth, float costFactor, float tps) {
	return {costFactor * rate / buildTime / tps, rate * maxHealth / buildTime / tps};
}

float Repaired(float health, float maxHealth, float gain) {
	const float next = health + gain;
	return next >= maxHealth - USED_UP ? maxHealth : next;
}

Amounts WreckValue(Amounts maxima, Amounts left) {
	return {maxima.m > Eco().Mass(NOTHING) ? maxima.m : std::max(0.0f, left.m), maxima.e > Eco().Energy(NOTHING) ? maxima.e : std::max(0.0f, left.e)};
}

Taken WreckStep(Amounts value, Amounts left, float rate, float factor, float multiplier, float tps) {
	Taken t;
	t.left = left;
	const float full = Larger(value.m, value.e);
	if (full <= NOTHING) {
		t.gone = true;
		return t;
	}
	const float part = factor * rate / (multiplier * full) / tps;
	const float m0 = std::max(0.0f, left.m);
	const float e0 = std::max(0.0f, left.e);
	const float wantM = value.m * part;
	const float wantE = value.e * part;
	const float gainM = std::min(m0, wantM);
	// REQ ECO-008 R2: each balance is capped by what remains. Float rounding
	// can exhaust the mass first, which must not strand the last energy.
	const float gainE = std::min(e0, wantE);
	const float m1 = m0 - gainM;
	const float e1 = e0 - gainE;
	if (UsedUp(m1, e1)) {       // used up: the rest, exactly
		t.gain = {m0, e0};
		t.gone = true;
		return t;
	}
	if (gainM <= 0 && gainE <= 0) return t;
	t.gain = {gainM, gainE};
	t.left = {m1, e1};
	t.progress = std::max(m1 / std::max(value.m, Eco().Mass(NOTHING)), e1 / std::max(value.e, Eco().Energy(NOTHING)));
	t.changed = true;
	return t;
}

Taken PropStep(Amounts left, Amounts maxima, float rate, float factor, float multiplier, float tps) {
	Taken t;
	t.left = left;
	// original Prop.lua GetReclaimCosts: time = multiplier x max(mass, energy) / rate, mass and energy paid evenly
	const float m0 = std::max(0.0f, left.m);
	const float e0 = std::max(0.0f, left.e);
	const float vm = maxima.m > Eco().Mass(NOTHING) ? maxima.m : m0;
	const float ve = maxima.e > Eco().Energy(NOTHING) ? maxima.e : e0;
	const float full = Larger(vm, ve);
	if (full <= NOTHING) {
		t.gone = true;
		return t;
	}
	const float part = factor * rate / (multiplier * full) / tps;
	const float takeM = std::min(m0, vm * part);
	const float takeE = std::min(e0, ve * part);
	const float m1 = m0 - takeM;
	const float e1 = e0 - takeE;
	t.gain.m = takeM;   // DS-000007, ECO-008 v4 R3: banked in full; settlement spends, shares or clamps it (FAF CUnitReclaimTask)
	t.gain.e = takeE;
	t.left = {m1, e1};
	t.gone = UsedUp(m1, e1);
	if (t.gone) {
		t.gain = {m0, e0};
		return t;
	}
	t.progress = std::max(m1 / std::max(vm, Eco().Mass(NOTHING)), e1 / std::max(ve, Eco().Energy(NOTHING)));
	t.changed = true;
	return t;
}

UnitReclaim UnitReclaimStep(float costMass, float costEnergy, float rate, float factor, float multiplier, float tps) {
	const float seconds = multiplier * Larger(costMass, costEnergy) / (factor * rate);
	return {seconds * tps > 1 ? 1.0f / (seconds * tps) : 1.0f};   // at least one settle
}

void Paid::Start(UnitId target, Amounts cost, float progress) {
	Entry& p = paid[static_cast<size_t>(target)];
	if (p.set) return;
	p = {{cost.m * progress, cost.e * progress}, true};
}

void Paid::Add(UnitId target, Amounts cost, float part, float share) {
	Entry& p = paid[static_cast<size_t>(target)];
	if (!p.set) return;
	p.amounts.m = p.amounts.m + cost.m * part * share;
	p.amounts.e = p.amounts.e + cost.e * part * share;
}

void Paid::Take(UnitId target, Amounts cost, float part) {
	Entry& p = paid[static_cast<size_t>(target)];
	if (!p.set) return;
	p.amounts.m = std::max(0.0f, p.amounts.m - cost.m * part);
	p.amounts.e = std::max(0.0f, p.amounts.e - cost.e * part);
}

bool Paid::Of(UnitId target, Amounts& out) const {
	const Entry& p = paid[static_cast<size_t>(target)];
	if (p.set) out = p.amounts;
	return p.set;
}

} // namespace KT1::Core::BuildSteps
