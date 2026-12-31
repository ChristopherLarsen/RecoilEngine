/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: factory holds and roll-off, set-up latency, build and repair (ECO-004 to ECO-007, ECO-012,
// ORD-006 R2) and the grants of their requests, in game_eco.lua's order of tests and float operations.

#include "Walk.h"

#include "Game/KT1/Core/Common/Reach.h"
#include "Game/KT1/Core/Common/SyncMath.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::BuildSteps {

namespace {

constexpr float STANDING = 1e-3f;        // REQ ORD-006 v3 R2 (case D): elmos a step; the start latency counts only once the builder has fully stopped
constexpr float SQUARE = 8.0f;           // REQ OUT-0001: elmos of a footprint square and of a map unit
constexpr float PERCENT = 100.0f;        // DESIGN: a share in whole per cent

// seconds from rest to cover dist at accel up to maxSpeed (REQ ECO-012 v13 R3c: travel on the motion values)
float IdealTravelS(float dist, float maxSpeed, float accel) {
	const float ramp = maxSpeed * maxSpeed / (accel + accel);   // distance to reach top speed
	if (dist <= ramp) return std::sqrt((dist + dist) / accel);
	return maxSpeed / accel + (dist - ramp) / maxSpeed;
}
constexpr float HALF = 0.5f;             // DESIGN: round half up, as the Lua's floor(x + 0.5)
constexpr int32_t SHOWN_MAX = 99;        // DESIGN: a job above this per cent shows as whole

} // namespace

void Walk::SetHold(UnitId unit, Hold hold) {
	if (!Valid(unit)) return;
	At(unit).holdNow = hold;
	if (hold != FREE) holding.Insert(unit);
	else holding.Erase(unit);
}

// whether the factory still holds after a finished unit: its timer, or (kinds with a gap) the unit not yet clear
// KT1 hot
bool Walk::Holding(UnitId factory, int32_t now, World& world) {
	if (!Valid(factory)) return false;
	const auto where = [&world](UnitId unit, float& x, float& z) {
		const UnitFacts u = world.Unit(unit);
		if (!u.exists || u.dead) return false;
		const Place p = world.Where(unit);
		x = p.x;
		z = p.z;
		return true;
	};
	Cleared cleared;
	const bool holds = rolloff.Holding(factory, static_cast<float>(now), where, &cleared);
	if (cleared.watch.unit < 0) return holds;
	world.Note(Column::RolloffStep, factory, 0, rolloff.Until(factory));
	const UnitFacts u = world.Unit(cleared.watch.unit);
	if (!u.exists || !Def(u.def).hasClear) return holds;
	// REQ ECO-012 R3: release to clear is the move-off delay, the travel and the check wait
	const Place p = world.Where(cleared.watch.unit);
	const RolloffTimes& t = rolloff.Times();
	const float fps = t.stepsPerSecond;
	const float dx = p.x - cleared.watch.x;
	const float dz = p.z - cleared.watch.z;
	world.Rolled({factory, cleared.watch.unit, (cleared.at - cleared.watch.released) / fps, cleared.watch.radius,
		std::sqrt(dx * dx + dz * dz), std::max(1.0f, t.checkS * fps) / fps, cleared.watch.extraS, t.restartS * fps / fps});
	return holds;
}

// why a factory is held this step (the tests of the build step's "blocked"), or free
Hold Walk::HoldReason(UnitId factory, int32_t now, World& world) {
	const bool fixed = TeamAt(world.Unit(factory).team).isFixed;
	if (world.Paused(factory)) return PAUSED;
	if (At(factory).frozen && !fixed) return TECH;
	// the gap itself shows nothing; a factory with a queue and no unit under way once it is over waits on its exit
	if (!world.Queued(factory) || world.Building(factory) != NONE || Holding(factory, now, world)) {
		At(factory).exitSince = -1;
		return FREE;
	}
	if (At(factory).exitSince < 0) At(factory).exitSince = now;
	return (now - At(factory).exitSince >= values.exitWait) ? LEAVING : FREE;
}

// KT1 hot
void Walk::HoldWalk(int32_t now, World& world) {
	walk.assign(builders.begin(), builders.end());
	for (const UnitId b : walk) {
		if (!builders.Contains(b)) continue;
		if (Def(DefOfBuilder(b, world)).factory) SetHold(b, HoldReason(b, now, world));
		if (latency.Engaged(b, now, values.settleSteps) && world.Paused(b)) latency.Hold(b, now, values.settleSteps);   // REQ ECO-008 v4 R5
	}
}

// REQ ECO-012 v11 R1 (cases A to C, 12.5 s a unit): a factory-built unit paid in full on one settle finishes, and
// its factory is released, on the next settle, so the unit finishes one settle after its last payment
void Walk::FinishWalk(int32_t now, World& world) {
	walk.assign(finishing.begin(), finishing.end());
	finishing.Clear();
	for (const UnitId target : walk) {
		const UnitFacts u = world.Unit(target);
		if (!u.exists || u.dead || u.progress >= 1) continue;
		const UnitId maker = BuiltBy(target);      // finishing the unit forgets it
		world.Note(Column::BuildProgress, target, 0, 1.0f);
		world.SetBuild(target, u.health, 1.0f);
		paid.Forget(target);                       // completed: a cancel has nothing to return
		if (maker != NONE) Release(maker, target, now, world);
		Push({EventKind::Built, target, maker, NONE, false, now});
	}
}

// KT1 hot
void Walk::BuildWalk(int32_t now, World& world) {
	shieldAsked.clear();
	proposed.resize(units.size());
	walk.assign(builders.begin(), builders.end());
	for (const UnitId b : walk) {
		if (builders.Contains(b)) BuildOne(b, now, world);
	}
	for (const Job& job : jobs) proposed[job.target] = 0;
}

// ECO-006 R3: a builder guarding a factory in its reach is that factory's assistant at once. Reach is the gap between
// the bodies (Core/Common/Reach.h, PARITY:faf-re CUnitRepairTask); one already working on the factory's line keeps on
// up to twice its build distance.
UnitId Walk::GuardedFactory(UnitId builder, int32_t now, World& world) {
	const Guards g = world.GuardsOf(builder);
	for (int32_t i = 0; i < g.count; ++i) {
		const UnitId factory = g.target[static_cast<size_t>(i)];
		const UnitFacts f = world.Unit(factory);
		if (!f.exists || f.dead || !Def(f.def).factory || !world.Allied(world.Unit(builder).team, f.team)) continue;
		const Place b = world.Where(builder);
		const Place at = world.Where(factory);
		const DefFacts& bd = Def(DefOfBuilder(builder, world));
		const DefFacts& fd = Def(f.def);
		const float gap = Reach::Gap(b.x - at.x, b.z - at.z, bd.side, fd.side);
		int32_t worked = NONE;
		bool feature = false;
		const bool working = Working(builder, now, worked, feature) && !feature && worked != NONE
			&& (worked == factory || BuiltBy(worked) == factory);
		return Reach::InReach(gap, bd.buildDistance, working) ? factory : NONE;
	}
	return NONE;
}

// one builder's current work: which target, whose set-up, and why it may be held (ECO-006 R1, R2; ECO-007 R4)
void Walk::BuildOne(UnitId builder, int32_t now, World& world) {
	UnitId target = world.Building(builder);
	// SPC-008: an idle station works on its own pick, including a damaged factory
	// itself. The ordinary work ledger shares the remainder with other engineers.
	if (target == NONE && !stationJobs.empty()) {
		const auto it = stationJobs.find(builder);
		if (it != stationJobs.end()) {
			const UnitId site = it->second.site;
			if (site != NONE && At(builder).rate > 0) WorkOn(builder, site, {WorkKind::Site, site}, false, now, world);
			return;
		}
	}
	const bool factory = Def(DefOfBuilder(builder, world)).factory;
	// idle with nothing queued: nothing below applies
	if (target == NONE && !factory && !world.HasOrders(builder)) return;
	if (target != NONE && At(builder).refused) target = NONE;     // REQ ORD-004 R3: not the engine's patrol work
	WorkKey key;
	if (target != NONE) key = {WorkKind::Site, target};
	bool viaFactory = false;
	if (!factory) {
		const UnitId guarded = GuardedFactory(builder, now, world);
		if (guarded != NONE) target = guarded;
		if (target != NONE) key = {WorkKind::Site, target};
		else key = {};
		const UnitId maker = target;
		const UnitFacts m = (maker != NONE) ? world.Unit(maker) : UnitFacts{};
		// ORD-005 R4: while repairing the guarded factory itself, the helper's
		// work must not be redirected to a unit on the production line.
		const bool repairing = At(builder).guardRepair && m.progress >= 1 && m.health < m.maxHealth;
		if (m.exists && Def(m.def).factory && !repairing) {
			key = {WorkKind::Factory, maker};              // one set-up per factory assisted
			SetHold(builder, SharedHold(maker));           // the assistant says why too
			// REQ ECO-012 R5: the assistant works on the unit the factory is building
			const UnitId made = world.Building(maker);
			if (made != NONE) {
				const UnitFacts u = world.Unit(made);
				if (u.exists && u.progress < 1) {
					target = made;
					viaFactory = true;
				}
			}
		}
		if (viaFactory && BuiltBy(target) == NONE && Valid(target)) At(target).builtBy = maker;
		if (HoldOf(builder) == FREE && BuiltBy(target) != NONE) SetHold(builder, SharedHold(BuiltBy(target)));
	}
	if (target != NONE && At(builder).rate > 0) WorkOn(builder, target, key, viaFactory, now, world);
}

// REQ ORD-006 v4 R2: a builder waits for its arm, then for work latency. Factories keep their roll-off.
bool Walk::SetupDone(UnitId builder, WorkKey key, bool anySpeed, int32_t now, World& world, const Aim& aim) {
	const Place p = world.Where(builder);
	const DefFacts& d = Def(DefOfBuilder(builder, world));
	Latency::Call call;
	call.key = key;
	call.now = now;
	call.settleSteps = values.settleSteps;
	// PARITY:faf-re CUnitRepairTask.cpp:480-560: in reach the original drops the move and works; it never asks for a standstill. An
	// aircraft bobs on the spot for as long as it hovers, so the wait for one kept it from starting (SPC-016-N, STN-T2-ALL)
	call.moving = p.speed > STANDING && !d.canFly;
	call.anySpeed = anySpeed;
	// a carrier builds inside itself; a factory's assistant stands set up; a guard repairing its unit is already helping
	call.immediate = d.command || d.factory || At(builder).carrier || key.kind == WorkKind::Factory
		|| At(builder).guardRepair;
	call.latencySteps = StartLatency(key.kind, values.workLatency, values.reclaimLatency);
	// DS-000119 (REQ ORD-006 v4 R2; PARITY: the original's build, repair and reclaim tasks wait until the builder arm is on
	// target; capture does not). The arm's unfold is its own wait: the latency after it is the work start latency.
	call.armGated = values.armTurn > 0 && d.hasArm && key.kind != WorkKind::Capture && key.kind != WorkKind::Factory
		&& !At(builder).carrier && !At(builder).guardRepair && !d.factory;
	if (call.armGated) {
		// REQ ORD-006 v4 R2: an open command arm skips unfolding only. Keep the legacy shortcut outside the arm gate.
		if (d.command && d.builder) call.immediate = false;
		call.latencySteps = values.workLatency;
		call.buildKind = key.kind == WorkKind::Site;
		call.unfoldCalls = d.armUnfold * values.armRefTick * values.settlesPerSecond;
		call.turnPerCall = values.armTurn / values.settlesPerSecond;
		call.onTarget = values.armOnTarget;
		const float len = std::sqrt(p.fx * p.fx + p.fz * p.fz);
		if (aim.has && len > 0) {
			const float dx = aim.x - p.x;
			const float dz = aim.z - p.z;
			if (dx * dx + dz * dz > 0) {
				call.hasBearing = true;
				// signed angle from the hull's front to the target, over the ground (x, z)
				call.bearing = SyncMath::Atan2(p.fx * dz - p.fz * dx, p.fx * dx + p.fz * dz);
			}
		}
	}
	const bool done = latency.Done(builder, call);
	world.Note(Column::WorkSince, builder, 0, static_cast<float>(latency.Since(builder)));
	return done;
}

void Walk::MarkWorking(UnitId builder, int32_t now, int32_t target, bool feature, World& world) {
	Unit& u = At(builder);
	u.worked = true;
	u.workedStep = now;
	u.workedTarget = target;
	u.workedFeature = feature;
	world.Note(Column::WorkTarget, builder, feature ? 1 : 0, static_cast<float>(target));
}

void Walk::Ask(int32_t team, Amounts amount, UnitId unit, const Job& job, World& world) {
	const uint32_t tag = static_cast<uint32_t>(jobs.size());
	jobs.push_back(job);
	world.Request(team, amount, unit, tag);
}

// a builder with a target and a rate: the build or repair step of this settle
void Walk::WorkOn(UnitId builder, UnitId target, WorkKey key, bool viaFactory, int32_t now, World& world) {
	if (!Valid(target)) return;
	const UnitFacts u = world.Unit(target);
	const int32_t team = world.Unit(builder).team;
	if (u.exists && u.team != team && !world.Allied(team, u.team)) return;
	const bool factory = Def(DefOfBuilder(builder, world)).factory;
	// SPC-008: a stationary builder with a yard map also passes IsFactoryUnit.
	// Its automatic assist must never take ownership of the assisted site.
	if (factory && !stationJobs.contains(builder) && u.exists && u.progress < 1) At(target).builtBy = builder;
	const UnitId maker = BuiltBy(target);
	const bool fixed = TeamAt(team).isFixed;
	// a fixed-time army has no roll-off gap, tech freeze or set-up time; a pause still holds (ECO-012 R3, R4; ORD-008)
	// DS-000164 (REQ ECO-012 v14 R4b; PARITY:faf-re CUnitRepairTask, CBuildTaskHelper): each builder obeys its own pause
	// only, so an assistant works on and pays its share while the factory is paused.
	const bool held = maker != NONE && Holding(maker, now, world);   // always asked: it also ends a finished watch
	const bool blocked = world.Paused(builder) || (!fixed && (held || (Valid(maker) && At(maker).frozen)));
	if (!u.exists || u.dead || blocked) return;
	Aim aim;
	if (!stationJobs.contains(builder) && u.exists) {
		const Place at = world.Where(target);
		aim = {true, at.x, at.z};
	}
	const bool setUp = stationJobs.contains(builder) || SetupDone(builder, key, viaFactory || key.kind == WorkKind::Factory, now, world, aim);
	if (!setUp && !fixed) return;
	const DefFacts& d = Def(u.def);
	const float rate = At(builder).rate * StationShare(builder);
	const float tps = values.settlesPerSecond;
	if (u.progress < 1 && fixed) {
		// every build takes the fixed time whatever the rates, free; one step per target per step
		if (At(target).fixedStep != now) {
			At(target).fixedStep = now;
			Advance(target, 1.0f / (TeamAt(team).fixed * tps), now, world);
		}
	} else if (u.progress < 1) {
		// All builders ask before the first grant. Reserve only the work left by earlier
		// requests in this settle. Any shortage is picked up from actual progress next time.
		const float from = std::max(u.progress, proposed[target]);
		float whole = BuildPart(rate, d.buildTime, tps);   // REQ ECO-004 R1
		if (const float quick = TeamAt(team).quick; quick > 0) {
			// God Mode: the build takes that long whatever the rates; the first builder of the settle asks for the whole step
			if (At(target).fixedStep == now) {
				MarkWorking(builder, now, target, false, world);
				return;
			}
			At(target).fixedStep = now;
			whole = 1.0f / (quick * tps);
		}
		const float part = std::min(whole, 1.0f - from);
		if (!(part > 0)) return;
		proposed[target] = from + part;
		MarkWorking(builder, now, target, false, world);
		paid.Start(target, {d.metal, d.energy}, u.progress);   // pre-existing progress counts as paid
		const Amounts factors = world.BuildFactors(builder);
		const Amounts cost{d.metal * factors.m, d.energy * factors.e};
		world.Note(Column::WorkPart, builder, 0, part);
		Ask(team, {cost.m * part, cost.e * part}, builder, {JobKind::Build, builder, target, part, 0, cost}, world);
	} else if (fixed) {
		if (u.health < u.maxHealth) world.SetHealth(target, u.maxHealth);   // a fixed-time army repairs at once, free
		const ShieldWork shield = world.ShieldOf(target);
		if (shield.perWork > 0 && shield.room > 0) world.RepairShield(target, shield.room);
		const FuelWork tank = u.airborne ? FuelWork{} : world.FuelOf(target);
		if (tank.perSecond > 0 && tank.room > 0) world.Refuel(target, tank.room);
	} else {
		// PARITY:faf-re CBuildTaskHelper.cpp:314-337, CUnitRepairTask.cpp:417-433: a builder has one piece of work and one rate.
		// Helping an upgrade takes all of it, a damaged hull waits.
		if (world.HelpsUpgrade(builder, target)) return;
		// 08-027/039: one work budget for a damaged hull and its raised shield.
		const ShieldWork shield = world.ShieldOf(target);
		const float from = std::max(u.health, proposed[target]);
		// DS-000167 PARITY:faf-re CBuildTaskHelper: a repair also fills the tank of a landed aircraft at the tank's own
		// speed, whatever the builder's rate. While the hull is damaged both run at half. The cost stays the full rate.
		const FuelWork tank = u.airborne ? FuelWork{} : world.FuelOf(target);
		const bool refuels = tank.perSecond > 0 && tank.room > 0;
		const float split = refuels && u.health < u.maxHealth ? 0.5f : 1.0f;   // DESIGN: the original's even split
		const float fuelGain = refuels ? tank.perSecond * split / tps : 0.0f;
		float shieldGain = 0, hullRate = rate * split;
		if (shield.perWork > 0 && shield.room > 0 && d.buildTime > 0) {
			float& reserved = shieldAsked[target];
			const float shieldRate = from < u.maxHealth ? rate * 0.5f : rate;
			shieldGain = std::min(std::max(0.0f, shield.room - reserved), shieldRate * shield.perWork / tps);
			reserved += shieldGain;
			if (shieldGain > 0) hullRate -= shieldRate;
		}
		if (from >= u.maxHealth && !(shieldGain > 0) && !refuels) return;
		const Repair r = RepairStep(std::max(0.0f, hullRate), d.buildTime, u.maxHealth, values.repairFactor, tps);
		const float gain = std::min(r.health, std::max(0.0f, u.maxHealth - from));
		if (!(gain > 0 || shieldGain > 0 || refuels)) return;
		proposed[target] = from + gain;
		MarkWorking(builder, now, target, false, world);
		float part = gain < r.health ? values.repairFactor * gain / u.maxHealth : r.costPart;
		if (shieldGain > 0) part += values.repairFactor * shieldGain / shield.perWork / d.buildTime;
		if (refuels) part = RepairStep(rate, d.buildTime, u.maxHealth, values.repairFactor, tps).costPart;
		const Amounts factors = world.BuildFactors(builder);
		Ask(team, {d.metal * part * factors.m, d.energy * part * factors.e}, builder,
			{JobKind::Repair, builder, target, shieldGain, gain, {fuelGain, 0}}, world);
	}
}

// REQ ECO-012 v11 R3f: the pair's own extra hold where given, else the factory's
float Walk::ExtraFor(int32_t factoryDef, int32_t unitDef) const {
	const auto pair = pairHold.find({factoryDef, unitDef});
	if (pair != pairHold.end()) return pair->second;
	const DefFacts& d = Def(factoryDef);
	return d.extraHold;
}

// the factory's hold after the unit it built is complete
void Walk::Release(UnitId factory, UnitId target, int32_t now, World& world) {
	if (!Valid(factory)) return;
	const UnitFacts f = world.Unit(factory);
	const int32_t factoryDef = f.exists ? f.def : NONE;
	if (Def(factoryDef).Gap()) {
		// REQ ECO-012 v2 R3: hold until the unit is clear
		const Place at = f.exists ? world.Where(factory) : Place{};
		const UnitFacts u = world.Unit(target);
		const int32_t unitDef = u.exists ? u.def : NONE;
		const DefFacts& d = Def(unitDef);
		const float released = static_cast<float>(now);
		if (ValidDef(unitDef) && d.canFly) {        // R3 (c): an aircraft leaves by itself
			rolloff.ReleasedAir(factory, released, ExtraFor(factoryDef, unitDef));
		} else if (f.exists) {
			const float side = static_cast<float>(std::max(d.xsize, d.zsize)) * SQUARE;
			const float share = Def(factoryDef).hasPad ? Def(factoryDef).padFree : values.padFree;
			Watch w;
			w.unit = target;
			// R2: clear of the build point. The unit still stands on it here, which is not the factory's centre at a shipyard
			const Place from = u.exists ? world.Where(target) : at;
			w.x = from.x;
			w.z = from.z;
			w.radius = d.hasClear ? d.clearDistance * SQUARE : side * share;     // R3 (b)
			w.extraS = ExtraFor(factoryDef, unitDef);
			const auto ideal = idealClear.find(unitDef);
			w.idealS = (ideal != idealClear.end()) ? ideal->second : -1.0f;      // KT1 lint: allow number-label below 0: measured
			if (ideal == idealClear.end() && values.idealStartS >= 0 && d.hasClear && d.maxSpeed > 0 && d.accel > 0) {
				w.idealS = values.idealStartS + IdealTravelS(w.radius, d.maxSpeed, d.accel);   // REQ ECO-012 v13 R3c: start-up plus travel on the motion values
			}
			w.released = released;
			rolloff.ReleasedOnGround(factory, w);     // checked at release, then every interval
		}
	} else {
		const UnitFacts u = world.Unit(target);
		rolloff.ReleasedFixed(factory, static_cast<float>(now), u.exists ? Def(u.def).rolloff : 0.0f);   // REQ ECO-012 v1 R3
	}
	world.Note(Column::RolloffStep, factory, 0, rolloff.Until(factory));
}

// REQ ECO-005 R2, R3: health grows by (max - start) times the share gained; damage is kept
void Walk::Advance(UnitId target, float part, int32_t now, World& world) {
	if (!Valid(target)) return;
	const UnitFacts u = world.Unit(target);
	if (!u.exists || u.dead || u.progress >= 1 || finishing.Contains(target)) return;
	float health = u.health;
	float progress = u.progress;
	BuildSteps::Advance(part, values.startHealth, u.maxHealth, health, progress);
	const UnitId maker = BuiltBy(target);          // finishing the unit forgets it
	world.Note(Column::Health, target, 0, health);
	// REQ ECO-012 v11 R1: a factory's unit (not a fixed-time army's) finishes on the next settle (FinishWalk); other
	// builds (ECO-004) finish on this one
	const UnitFacts m = (maker != NONE) ? world.Unit(maker) : UnitFacts{};
	if (progress >= 1 && m.exists && Def(m.def).factory && !TeamAt(world.Unit(target).team).isFixed) {
		world.SetHealth(target, health);
		finishing.Insert(target);
		return;
	}
	world.Note(Column::BuildProgress, target, 0, progress);
	world.SetBuild(target, health, progress);
	if (progress < 1) return;
	paid.Forget(target);                           // completed: a cancel has nothing to return
	if (maker != NONE) Release(maker, target, now, world);
	Push({EventKind::Built, target, maker, NONE, false, now});
}

// a build or repair job's share in a shortage, in whole per cent, while it is below 100
void Walk::WorkShare(UnitId builder, float share, int32_t now, World& world) {
	if (!Valid(builder)) return;
	Unit& u = At(builder);
	u.workSeen = now;
	int32_t pct = static_cast<int32_t>(std::floor(PERCENT * share + HALF));
	if (pct > SHOWN_MAX) pct = static_cast<int32_t>(PERCENT);
	const int32_t whole = static_cast<int32_t>(PERCENT);
	if (pct == ((u.workSent >= 0) ? u.workSent : whole)) return;
	u.workSent = static_cast<int16_t>((pct != whole) ? pct : NONE);
	if (u.workSent >= 0) shownWork.Insert(builder);
	else shownWork.Erase(builder);
	world.Note(Column::WorkPct, builder, 0, static_cast<float>(pct));
	world.UnitValue(builder, Param::WorkPct, static_cast<float>(pct));
}

void Walk::Grant(uint32_t tag, float share, int32_t now, World& world) {
	if (tag >= jobs.size()) return;
	const Job job = jobs[tag];
	if (job.kind == JobKind::Build) {
		paid.Add(job.target, job.cost, job.part, share);
		Amounts total;
		if (paid.Of(job.target, total)) {
			world.Note(Column::Paid, job.target, 0, total.m);
			world.Note(Column::Paid, job.target, 1, total.e);
		}
		WorkShare(job.builder, share, now, world);
		Advance(job.target, job.part * share, now, world);
	} else if (job.kind == JobKind::Repair) {
		WorkShare(job.builder, share, now, world);
		const UnitFacts u = world.Unit(job.target);
		if (!u.exists) return;
		if (job.part > 0) world.RepairShield(job.target, job.part * share);
		if (job.cost.m > 0 && share > 0 && !u.airborne) world.Refuel(job.target, job.cost.m);   // whole whatever the share
		if (job.gain > 0) {
			const float health = Repaired(u.health, u.maxHealth, job.gain * share);   // full exactly
			world.Note(Column::Health, job.target, 0, health);
			world.SetHealth(job.target, health);
		}
	} else {
		if (!world.Unit(job.target).exists) return;
		if (job.kind == JobKind::CaptureOwn) {
			// ECO-010 v4 R3: the captor's counter moves only when its own step is paid in full
			if (!capture.FundOwn(job.builder, job.gain, job.cost.e * share)) return;
			capture.Grant(job.builder, job.target, job.part);
		} else if (job.kind == JobKind::CaptureGroup) {
			if (!capture.Fund(job.target, job.gain, job.cost.e * share)) return;
			// One request per target. Its consecutive jobs hold the independent counters of this step's captors.
			for (size_t i = tag; i < jobs.size(); ++i) {
				const Job& worker = jobs[i];
				if (worker.kind != JobKind::CaptureGroup || worker.target != job.target) break;
				capture.Grant(worker.builder, worker.target, worker.part);
			}
		} else {
			// Older v2 saves can have an individual request still awaiting its grant.
			capture.Grant(job.builder, job.target, job.part * share);
		}
		float progress = 0;
		if (capture.Progress(job.target, progress)) world.Note(Column::CaptureProgress, job.target, 0, progress);
	}
}

} // namespace KT1::Core::BuildSteps
