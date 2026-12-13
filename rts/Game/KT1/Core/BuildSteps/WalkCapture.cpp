/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: capture (ECO-010) and the Allow call-ins' judgement (ECO-010 R6 and case E, BLD-001 R7: a
// structure that needs a mass or hydrocarbon deposit), in game_eco.lua's order of tests and float operations.

#include "Walk.h"

#include <algorithm>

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
		if (!u.exists) return false;
		team = u.team;
		return true;
	};
	while (cursor < walk.size()) {
		const UnitId target = walk[cursor];
		CaptureResult r;
		if (capture.Resolve(target, now, army, r)) {
			if (r.end == CaptureEnd::Done) {
				waiting = target;
				waitingTeam = r.team;
				stage = Stage::CaptureDestroy;
				out = {Await::Capture, target, NONE};
				return true;
			}
			if (world.Unit(target).exists) {
				const float shown = (r.end == CaptureEnd::Lost) ? 0.0f : r.progress;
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
	if (u.exists && world.MayCreate(u.def, waitingTeam)) {   // 02-074: over the cap the target stays as it is
		const Place place = world.Where(waiting);
		oldHealth = u.health;
		oldMaxHealth = u.maxHealth;
		world.Destroy(waiting);
		successor = world.Create(u.def, place, u.facing, waitingTeam);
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
	}
	world.Note(Column::Captured, waiting, 0, static_cast<float>(successor));
	world.Note(Column::Captured, waiting, 1, static_cast<float>(waitingTeam));
	Push({EventKind::Captured, waiting, successor, waitingTeam, false, now});
	++cursor;
	stage = Stage::CaptureSettle;
}

// REQ ECO-010 R1 to R4: this step's captors, in captor order (it decides who takes the last room); the progress costs
// the target's energy evenly and is an economy request with no unit
// KT1 hot
void Walk::CaptureWalk(int32_t now, World& world) {
	capture.EndOffers();
	walk.assign(captors.begin(), captors.end());
	for (const UnitId b : walk) {
		const UnitId target = At(b).captureStep;
		if (target == NONE) continue;
		const float rate = At(b).rate;
		if (!Valid(target)) continue;
		const UnitFacts u = world.Unit(target);
		if (!u.exists || u.dead || !(rate > 0) || !Def(u.def).capturable) continue;
		if (!SetupDone(b, {WorkKind::Capture, target}, false, now, world)) continue;
		const DefFacts& d = Def(u.def);
		const int32_t team = world.Unit(b).team;
		const float wanted = values.captureFactor * rate / d.buildTime / values.settlesPerSecond;
		const float step = capture.Offer(b, team, target, now, wanted);
		world.Note(Column::CaptureTeam, target, 0, static_cast<float>(team));
		if (step > 0) {
			// a fixed-time army (a development gadget's) pays nothing for any consumer
			const float energy = TeamAt(team).isFixed ? 0.0f : d.energy * step;
			Ask(team, {0, energy}, NONE, {JobKind::Capture, b, target, step, 0, {}}, world);
		}
	}
	for (const UnitId b : captors) At(b).captureStep = NONE;
	captors.Clear();
	capture.EndOffers();
}

void Walk::GiveGains(World& world) {
	for (size_t i = 0; i < teams.size(); ++i) {
		const Team& t = teams[i];
		if (t.hasGain || t.hasGainE)
			world.Gain(static_cast<int32_t>(i), {t.hasGain ? t.gain : 0.0f, t.hasGainE ? t.gainE : 0.0f});
	}
}

// REQ ECO-010 v2 R6: a captor given another order loses the progress it made
void Walk::DropCaptor(UnitId captor, UnitId target, World& world) {
	if (captors.Erase(captor)) At(captor).captureStep = NONE;   // the engine's last step of this frame must not count
	latency.Forget(captor);                     // REQ ORD-006 R2: a new capture order waits its start latency again
	if (capture.Drop(captor, target) && world.Unit(target).exists) {
		world.Note(Column::CaptureProgress, target, 0, 0);
		world.SetCapture(target, 0);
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
	const UnitId captured = Valid(ask.unit) ? capture.Of(ask.unit) : NONE;
	const bool same = ask.command == commands.capture && ask.params >= 1 && ask.p[0] == static_cast<float>(captured);
	if (captured != NONE && !ask.queued && !same) DropCaptor(ask.unit, captured, world);
	bool allow = true;
	if (ask.command == commands.capture && ask.params == 1) {
		// REQ ECO-010 case E: a unit that cannot be captured is refused
		const UnitFacts u = world.Unit(static_cast<UnitId>(ask.p[0]));
		allow = !u.exists || Def(u.def).capturable;
	} else if (ask.command < 0 && NeedsPoint(Def(-ask.command)) && ask.params >= FACING_PARAM) {
		const float turn = (ask.params > FACING_PARAM) ? ask.p[FACING_PARAM] : 0.0f;
		const int facing = (turn == EAST) ? EAST_FACING : ((turn == WEST) ? WEST_FACING : 0);
		allow = PointFree(-ask.command, ask.p[0], ask.p[2], facing, world);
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
