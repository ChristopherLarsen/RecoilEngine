/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: capture (ECO-010) and the Allow call-ins' judgement (ECO-010 R6 and case E, BLD-001 R7: a
// structure that needs a mass or hydrocarbon deposit), in game_eco.lua's order of tests and float operations.

#include "Walk.h"

#include "Game/KT1/Core/Builders/RepairHold.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::BuildSteps {

namespace {

constexpr float AROUND = 64.0f;      // DESIGN: elmos around a deposit searched for the structure on it
constexpr float EAST = 1.0f;         // REQ OUT-0001: the facings that turn a footprint
constexpr float WEST = 3.0f;         // REQ OUT-0001
constexpr int EAST_FACING = 1;       // REQ OUT-0001
constexpr int WEST_FACING = 3;       // REQ OUT-0001
constexpr int FACING_PARAM = 3;      // DESIGN: a build order's fourth parameter

// the deposit kind a def needs: a mass point wins when a malformed def asks for both
bool NeedsPoint(const DefFacts& d) { return d.needsPoint || d.needsHydrocarbon; }
bool HydroPoint(const DefFacts& d) { return d.needsHydrocarbon && !d.needsPoint; }

} // namespace

void Walk::BeginCaptureSettle() {
	capture.Targets(walk);
	cursor = 0;
	stage = Stage::CaptureSettle;
}

// the state of the last step first: a complete capture changes sides, an unattended one is lost, the rest shows
// true: the caller reads what carries over and marks the unit before it is destroyed
bool Walk::NextCapture(int32_t now, World& world, Pending& out) {
	const auto army = [&world](UnitId captor, int32_t& team) {
		const UnitFacts u = world.Unit(captor);
		if (!u.exists || u.dead) return false;
		team = u.team;
		return true;
	};
	while (cursor < walk.size()) {
		const UnitId target = walk[cursor];
		CaptureResult r;
		capture.Captors(target, captorList);
		if (capture.Resolve(target, now, army, r)) {
			const UnitFacts u = world.Unit(target);
			// PARITY:02-086 a script may protect the target after the final grant but before resolution.
			// DS-000174: so may the target take off; its captors' orders end at their next step.
			if (u.noCapture || Builders::CaptureRefused(u.airborne)) {
				capture.Protect(target);
				r.end = CaptureEnd::Lost;
			}
			// 02-074: preflight before the pause marks the old unit for destruction without remains.
			if (r.end == CaptureEnd::Done && u.exists && !u.dead && !world.Allied(r.team, u.team)
					&& world.MayCreate(u.def, r.team)) {
				waiting = target;
				waitingTeam = r.team;
				stage = Stage::CaptureDestroy;
				out = {Await::Capture, target, NONE};
				return true;
			}
			// DS-000093 (PARITY:faf-re CaptureUnit): a transfer the unit cap refuses ends the order; it never retries
			if (r.end == CaptureEnd::Done && u.exists && !u.dead && !world.Allied(r.team, u.team)) {
				for (const UnitId c : captorList) {
					if (At(c).captureStep == target) At(c).captureStep = NONE;
					world.EndCapture(c, target);
				}
			}
			if (u.exists && !u.dead) {
				const float shown = r.end == CaptureEnd::Running ? r.progress : 0.0f;
				world.Note(Column::CaptureProgress, target, 0, shown);
				world.SetCapture(target, shown);
			}
		}
		++cursor;
	}
	return false;
}

// REQ ECO-010 R5: the target belongs to the capturing army as a new unit with a new identity
void Walk::CaptureDestroy(World& world, Pending& out) {
	const UnitFacts u = world.Unit(waiting);
	successor = NONE;
	if (u.exists && !u.dead) {
		const Place place = world.Where(waiting);
		oldHealth = u.health;
		oldMaxHealth = u.maxHealth;
		const HeldCargo held = world.HoldCargo(waiting, waitingTeam);   // DS-000045: the cargo is not lost with the transport
		world.Destroy(waiting);
		successor = world.Create(u.def, place, u.facing, waitingTeam);
		if (successor != NONE && !held.Empty()) world.BoardCargo(successor, held);
	}
	stage = Stage::CaptureCarry;
	out = {Await::Captured, waiting, successor};
}

// health carries over (the caller has carried veterancy)
void Walk::CaptureCarry(int32_t now, World& world) {
	if (successor != NONE) {
		world.SetMaxHealth(successor, oldMaxHealth);
		world.Note(Column::Health, successor, 0, oldHealth);
		world.SetHealth(successor, oldHealth);
		world.Note(Column::Captured, waiting, 0, static_cast<float>(successor));
		world.Note(Column::Captured, waiting, 1, static_cast<float>(waitingTeam));
		Push({EventKind::Captured, waiting, successor, waitingTeam, false, now});
	}
	++cursor;
	stage = Stage::CaptureSettle;
}

// REQ ECO-010 v4 R1 to R4: independent counters, and each captor asks its own army for its own cost a step
// (PARITY:faf-re CUnitCaptureTask.cpp), so captors starting together on full stores pay E x ceil(Tmin / N) x sum(1 / Ti).
// R4: under shortage the whole step is asked every time and grants carry over, so progress scales with the share
// (the original asks only what is missing; not adopted, Codex #323 point 1).
// KT1 hot
void Walk::CaptureWalk(int32_t now, World& world) {
	walk.clear();
	captorList.clear();   // the captors whose order ends
	for (const UnitId b : captors) {
		const UnitId target = At(b).captureStep;
		if (target == NONE) continue;
		const float rate = At(b).rate;
		if (!Valid(target) || !(rate > 0) || !(values.captureFactor > 0)) continue;
		const UnitFacts u = world.Unit(target);
		const UnitFacts worker = world.Unit(b);
		if (!u.exists || u.dead || u.beingBuilt || !worker.exists || worker.dead || u.noCapture || !Def(u.def).capturable
				|| world.Allied(worker.team, u.team)) continue;
		if (Builders::CaptureRefused(u.airborne)) {   // DS-000174: no progress, no energy, and the order ends
			captorList.push_back(b);
			continue;
		}
		if (!SetupDone(b, {WorkKind::Capture, target}, false, now, world)) continue;
		walk.push_back(b);
	}
	std::sort(walk.begin(), walk.end(), [this](UnitId a, UnitId b) {
		const UnitId left = At(a).captureStep;
		const UnitId right = At(b).captureStep;
		return left == right ? a < b : left < right;
	});
	for (size_t i = 0; i < walk.size();) {
		const UnitId target = At(walk[i]).captureStep;
		size_t end = i + 1;
		while (end < walk.size() && At(walk[end]).captureStep == target) ++end;
		const float count = static_cast<float>(end - i);
		const int32_t targetDef = world.Unit(target).def;
		const CaptureCargo cargo = world.CargoOf(target);
		// The original's GetCaptureCosts gives an unfinished target no time and no energy: one tick, free (cargo still counts).
		const bool unfinished = world.Unit(target).progress < 1.0f;
		float cost = unfinished ? 0.0f : Def(targetDef).energy;
		for (const int32_t def : cargo.defs) cost += Def(def).energy;
		const size_t first = jobs.size();
		float best = -1;
		int32_t team = NONE;
		for (; i < end; ++i) {
			const UnitId b = walk[i];
			const int32_t army = world.Unit(b).team;
			// REQ CMD-006 v5 R7: round each carried unit separately, at least one tick apiece.
			const float rate = values.captureFactor * At(b).rate;
			const auto duration = [&](int32_t def) {
				return std::max(1.0f, std::floor(Def(def).buildTime * values.settlesPerSecond / rate));
			};
			float ticks = unfinished ? 1.0f : duration(targetDef);
			for (const int32_t def : cargo.defs) ticks += duration(def);
			float next = 0;
			const float step = capture.Offer(b, army, target, now, count, ticks, next);
			const float own = 1.0f / ticks;   // whole even when the counter clamps, as the original
			jobs.push_back({JobKind::CaptureOwn, b, target, step, own, {}});
			if (next > best || (next == best && army < team)) {
				best = next;
				team = army;
			}
		}
		world.Note(Column::CaptureTeam, target, 0, static_cast<float>(team));
		for (size_t k = first; k < jobs.size(); ++k) {
			Job& job = jobs[k];
			// PARITY:faf-re CEconomy.cpp:236-242, 458-459 with CUnitCaptureTask.cpp:465: a step asks only for what it still lacks and counts
			// once it is paid in full, so beside other consumers in a shortage a capture all but stands still
			job.cost.e = std::clamp(job.gain - capture.Banked(job.builder), 0.0f, job.gain);
			const int32_t army = world.Unit(job.builder).team;
			world.Request(army, {0, TeamAt(army).isFixed ? 0.0f : cost * job.cost.e}, NONE, static_cast<uint32_t>(k));
		}
	}
	for (const UnitId b : captorList) world.EndCapture(b, At(b).captureStep);
	for (const UnitId b : captors) At(b).captureStep = NONE;
	captors.Clear();
}

void Walk::GiveGains(World& world) {
	for (size_t i = 0; i < teams.size(); ++i) {
		const Team& t = teams[i];
		if (t.hasGain || t.hasGainE)
			world.Gain(static_cast<int32_t>(i), {t.hasGain ? t.gain : 0.0f, t.hasGainE ? t.gainE : 0.0f});
	}
}

// REQ ECO-010 v3 R6: a captor given another order loses the progress it made
void Walk::DropCaptor(UnitId captor, UnitId target, World& world) {
	if (captors.Erase(captor)) At(captor).captureStep = NONE;   // the engine's last step of this frame must not count
	latency.Forget(captor);                     // REQ ORD-006 R2: a new capture order waits its start latency again
	if (capture.Of(captor) == target && target != NONE) {
		capture.Drop(captor, target);
		if (!world.Unit(target).exists) return;
		float progress = 0;
		capture.Progress(target, progress);
		world.Note(Column::CaptureProgress, target, 0, progress);
		world.SetCapture(target, progress);
	}
}

// one structure per deposit; an extractor being replaced by its upgrade frees the point
bool Walk::PointTaken(const Core::Placement::Deposit& point, bool hydrocarbon, World& world) {
	const Core::Placement::Rect r = Core::Placement::DepositRect(point, values.cell);
	nearby.clear();
	world.Near({r.x1 - AROUND, r.z1 - AROUND, r.x2 + AROUND, r.z2 + AROUND}, nearby);
	return std::any_of(nearby.begin(), nearby.end(), [&](const NearUnit& n) {
		const DefFacts& d = Def(n.def);
		if (!(hydrocarbon ? d.needsHydrocarbon : d.needsPoint) || n.dead) return false;
		return Core::Placement::Overlap(Core::Placement::Around(n.x, n.z,
			Core::Placement::FootprintHalf(d.xsize, d.zsize, 0)), r);
	});
}

// REQ BLD-001 R7, R10: the footprint snapped to the grid is nested with a free deposit of its own kind
bool Walk::PointFree(int32_t def, float x, float z, int32_t facing, World& world) {
	const DefFacts& d = Def(def);
	const bool hydrocarbon = HydroPoint(d);
	const Core::Placement::Half half = Core::Placement::FootprintHalf(d.xsize, d.zsize, facing);
	float sx = 0;
	float sz = 0;
	Core::Placement::Snap(x, z, half, values.cell, d.fine, sx, sz);
	const auto& list = hydrocarbon ? hydroPoints : points;
	const int found = Core::Placement::Find(list, Core::Placement::Around(sx, sz, half), values.cell);
	return found >= 0 && !PointTaken(list[static_cast<size_t>(found)], hydrocarbon, world);
}

bool Walk::AllowCommand(const CommandAsk& ask, World& world) {
	bool allow = true;
	if (ask.command == commands.capture && ask.params == 1) {
		// REQ ECO-010 case E: a unit that cannot be captured is refused
		const UnitFacts u = world.Unit(static_cast<UnitId>(ask.p[0]));
		allow = !u.exists || (!u.noCapture && !u.beingBuilt && Def(u.def).capturable && !world.Allied(world.Unit(ask.unit).team, u.team));
	} else if (ask.command < 0 && NeedsPoint(Def(-ask.command)) && ask.params >= FACING_PARAM) {
		const float turn = (ask.params > FACING_PARAM) ? ask.p[FACING_PARAM] : 0.0f;
		const int facing = (turn == EAST) ? EAST_FACING : ((turn == WEST) ? WEST_FACING : 0);
		allow = PointFree(-ask.command, ask.p[0], ask.p[2], facing, world);
	}
	if (allow && !ask.queued && Valid(ask.unit)) {
		const UnitId active = capture.Of(ask.unit);
		const UnitId pending = At(ask.unit).captureStep;
		const UnitId target = active != NONE ? active : pending;
		const bool same = ask.command == commands.capture && ask.params == 1 && ask.p[0] == static_cast<float>(target);
		if (target != NONE && !same) DropCaptor(ask.unit, target, world);
	}
	world.Note(Column::AllowAnswer, ask.unit, ask.command, allow ? 1.0f : 0.0f);
	return allow;
}

bool Walk::AllowCreation(const CreationAsk& ask, World& world) {
	if (!NeedsPoint(Def(ask.def)) || !ask.placed) return true;
	const bool allow = PointFree(ask.def, ask.x, ask.z, ask.facing, world);
	world.Note(Column::AllowAnswer, NONE, ask.def, allow ? 1.0f : 0.0f);
	return allow;
}

} // namespace KT1::Core::BuildSteps
