/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: see Walk.h. The state, the changes from outside and the step's resumable order, as game_eco.lua's
// GameFrame has it.

#include "Walk.h"

#include <algorithm>

namespace KT1::Core::BuildSteps {

void Walk::Init(int32_t maxUnits, int32_t teamCount, const Values& v, std::vector<DefFacts> unitDefs, CommandIds ids) {
	values = v;
	defs = std::move(unitDefs);
	commands = ids;
	units.assign(static_cast<size_t>(std::max<int32_t>(0, maxUnits)), {});
	teams.assign(static_cast<size_t>(std::max<int32_t>(0, teamCount)), {});
	for (Core::SortedIdList* list : {&builders, &reclaimers, &captors, &newUnits, &holding, &full, &shownHold,
			&shownWork, &shownFull, &finishing})
		list->Init(maxUnits);
	latency.Init(maxUnits);
	rolloff.Init(maxUnits, Times());
	paid.Init(maxUnits);
	capture.Init(maxUnits, values.captureGrace);
	unitReclaim.clear();
	stationJobs.clear();
	toWreck.clear();
	wrecks.clear();
	wreckValue.clear();
	wreckMult.clear();
	pairHold.clear();
	idealClear.clear();
	points.clear();
	hydroPoints.clear();
	jobs.clear();
	events.clear();
	drained = 0;
	stage = Stage::Idle;
	walk.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
	jobs.reserve(static_cast<size_t>(std::max<int32_t>(0, maxUnits)));
}

const DefFacts& Walk::Def(int32_t def) const {
	static const DefFacts NOTHING;
	return ValidDef(def) ? defs[static_cast<size_t>(def)] : NOTHING;
}

int32_t Walk::DefOfBuilder(UnitId unit, World& world) {
	if (!Valid(unit)) return NONE;
	if (At(unit).def == NONE) {
		const UnitFacts u = world.Unit(unit);
		if (u.exists) At(unit).def = u.def;
	}
	return At(unit).def;
}

Walk::Team& Walk::TeamAt(int32_t team) {
	static Team nobody;
	if (team < 0 || static_cast<size_t>(team) >= teams.size()) {
		nobody = {};
		return nobody;
	}
	return teams[static_cast<size_t>(team)];
}

RolloffTimes Walk::Times() const {
	return {static_cast<float>(values.stepsPerSecond), values.animSteps, values.checkS, values.restartS, values.clearAirS};
}

// REQ ECO-005 R1 (the start health comes next step), ECO-012 R3b (an idle gap factory shows progress after the restart)
void Walk::Created(const Input& in) {
	if (!Valid(in.unit)) return;
	const DefFacts& own = Def(in.def);
	if (own.builder && !At(in.unit).builder) {
		At(in.unit).builder = true;
		At(in.unit).rate = own.buildSpeed;
		builders.Insert(in.unit);
	}
	if (!in.on) newUnits.Insert(in.unit);   // PARITY:09-013 a rebuild already got its starting HP from the wreck
	const DefFacts& maker = Def(in.otherDef);
	if (in.other == NONE || !maker.factory) return;
	At(in.unit).builtBy = in.other;
	if (maker.Gap() && Valid(in.other)) rolloff.Started(in.other, static_cast<float>(in.now));
}

// what game_eco.lua's UnitDestroyed forgets: not the factory a target was built by, nor a unit reclaim or wreck order
void Walk::Destroyed(UnitId unit) {
	if (!Valid(unit)) return;
	Unit fresh;
	fresh.builtBy = At(unit).builtBy;
	fresh.holdNow = At(unit).holdNow;
	fresh.fullNow = At(unit).fullNow;
	At(unit) = fresh;
	for (Core::SortedIdList* list : {&builders, &reclaimers, &captors, &newUnits, &shownHold, &shownWork, &shownFull,
			&finishing})
		list->Erase(unit);
	latency.Forget(unit);
	rolloff.Forget(unit);
	paid.Forget(unit);
	capture.Destroyed(unit);
}

void Walk::TakeFacts(const Facts& facts) {
	for (Unit& u : units) u.refused = u.guardRepair = u.carrier = u.frozen = false;
	for (const UnitId id : facts.refused) if (Valid(id)) At(id).refused = true;
	for (const UnitId id : facts.guardRepair) if (Valid(id)) At(id).guardRepair = true;
	for (const UnitId id : facts.carriers) if (Valid(id)) At(id).carrier = true;
	for (const UnitId id : facts.frozen) if (Valid(id)) At(id).frozen = true;
	for (Team& t : teams) {
		t.isFixed = false;
		t.quick = 0;
	}
	for (const auto& [team, seconds] : facts.fixed) {
		Team& t = TeamAt(team);
		t.isFixed = true;
		t.fixed = seconds;
	}
	for (const auto& [team, seconds] : facts.quick) TeamAt(team).quick = seconds;
}

void Walk::Apply(const Input& in) {
	const bool valid = Valid(in.unit);
	if (valid && (in.op == Op::Given || in.op == Op::Destroyed)) {
		// An engine step reported just before a transfer or death must not start a new capture afterwards.
		for (const UnitId b : captors) {
			if (b == in.unit || At(b).captureStep == in.unit) At(b).captureStep = NONE;
		}
	}
	switch (in.op) {
		case Op::Created: Created(in); break;
		case Op::Existing:
			if (valid && Def(in.def).builder && !At(in.unit).builder) {
				At(in.unit).builder = true;
				At(in.unit).rate = Def(in.def).buildSpeed;
				builders.Insert(in.unit);
			}
			break;
		case Op::Finished:
			if (valid) {
				At(in.unit).builtBy = NONE;
				paid.Forget(in.unit);
			}
			break;
		case Op::Destroyed: Destroyed(in.unit); break;
		case Op::Given: if (valid) capture.Given(in.unit); break;
		case Op::BuildSpeed:
			if (valid) {
				At(in.unit).builder = true;
				At(in.unit).rate = in.value;
				builders.Insert(in.unit);
			}
			break;
		case Op::BuiltBy: if (valid) At(in.unit).builtBy = in.other; break;
		case Op::ReclaimStep: if (valid) unitReclaim[in.unit] = in.other; break;
		case Op::StationWork:
			if (valid && At(in.unit).builder && in.value > 0 && in.other >= 0) {
				stationJobs[in.unit] = {in.on ? NONE : in.other, std::min(1.0f, in.value)};
				if (in.on) {
					At(in.unit).reclaimStep = in.other;
					reclaimers.Insert(in.unit);
				}
			}
			break;
		case Op::FeatureStep:
			if (valid) {
				At(in.unit).reclaimStep = in.other;
				reclaimers.Insert(in.unit);
			}
			break;
		case Op::CaptureStep:
			if (valid) {
				At(in.unit).captureStep = in.other;
				captors.Insert(in.unit);
			}
			break;
		case Op::ForgetPaid: if (valid) paid.Forget(in.unit); break;
		case Op::WreckMult:
			if (in.on) wreckMult[in.unit] = in.value;
			else wreckMult.erase(in.unit);
			break;
		case Op::WreckMade: wrecks[in.unit] = {true, in.on ? in.other : NONE}; break;
		case Op::PairHold: pairHold[{in.unit, in.def}] = in.value; break;
		case Op::IdealClear: idealClear[in.unit] = in.value; break;
		case Op::Values:
			values = in.values;
			rolloff.SetTimes(Times());
			capture.SetGrace(values.captureGrace);
			break;
		case Op::Facts: TakeFacts(in.facts); break;
		case Op::Points: points = in.points; break;
		case Op::HydroPoints: hydroPoints = in.points; break;
		case Op::CheatFixed: {   // 27-015: the cheat's fixed-time army
			if (in.other < 0 || static_cast<size_t>(in.other) >= teams.size()) break;
			Team& t = TeamAt(in.other);
			t.isFixed = in.value > 0.0f;
			t.fixed = in.value > 0.0f ? in.value : 0.0f;
			break;
		}
	}
}

void Walk::Push(Event event) { events.push_back(event); }

std::span<const Event> Walk::Drain() {
	const std::span<const Event> all(events);
	const std::span<const Event> fresh = all.subspan(std::min(drained, all.size()));
	drained = all.size();
	return fresh;
}

// REQ ECO-005 R1: a new construction starts at the construction start health
void Walk::StartHealth(World& world) {
	walk.assign(newUnits.begin(), newUnits.end());
	for (const UnitId id : walk) {
		if (!newUnits.Contains(id)) continue;
		const UnitFacts u = world.Unit(id);
		if (u.exists && u.progress <= 0) {
			world.Note(Column::Health, id, 0, values.startHealth);
			world.SetHealth(id, values.startHealth);
		} else if (u.exists && u.progress >= 1) {
			At(id).builtBy = NONE;
		}
	}
	newUnits.Clear();
}

void Walk::BeginSettle() {
	for (const UnitId id : holding) At(id).holdNow = FREE;
	for (const UnitId id : full) At(id).fullNow = false;
	holding.Clear();
	full.Clear();
	jobs.clear();
	for (Team& t : teams) {
		t.gain = 0;
		t.gainE = 0;
		t.hasGain = false;
		t.hasGainE = false;
		t.full = 0;
	}
}

// the order of game_eco.lua's GameFrame: holds, build and repair, (shields), feature and unit reclaim, (wrecks), the
// readouts, the capture settle, this step's captors
bool Walk::Step(int32_t now, World& world, Pending& out) {
	if (stage == Stage::Idle) {
		events.clear();
		drained = 0;
		StartHealth(world);
		if (now % values.settleSteps != 0) return false;     // DESIGN: the work is done once per settle
		BeginSettle();
		FinishWalk(now, world);
		HoldWalk(now, world);
		BuildWalk(now, world);
		stage = Stage::AfterBuild;
		out = {Await::Shields, NONE, NONE};
		return true;
	}
	if (stage == Stage::AfterBuild) {
		FeatureWalk(now, world);
		stationJobs.clear();
		BeginUnitReclaim();
	}
	if (stage == Stage::UnitDestroy) UnitDestroy(now, world);
	if (stage == Stage::UnitReclaim) {
		if (NextUnitReclaim(now, world, out)) return true;
		unitReclaim.clear();
		stage = Stage::Wrecks;
		if (!toWreck.empty()) {
			out = {Await::Wrecks, NONE, NONE};
			return true;
		}
	}
	if (stage == Stage::Wrecks) {
		GiveWreckOrders(world);
		for (const UnitId b : reclaimers) At(b).reclaimStep = NONE;
		reclaimers.Clear();
		Readouts(now, world);
		BeginCaptureSettle();
	}
	if (stage == Stage::CaptureDestroy) {
		CaptureDestroy(world, out);
		return true;
	}
	if (stage == Stage::CaptureCarry) CaptureCarry(now, world);
	if (NextCapture(now, world, out)) return true;
	CaptureWalk(now, world);
	GiveGains(world);
	stage = Stage::Idle;
	return false;
}

bool Walk::Working(UnitId builder, int32_t now, int32_t& target, bool& feature) const {
	if (!Valid(builder)) return false;
	const Unit& u = At(builder);
	if (!u.worked || u.workedStep < now - values.settleSteps) return false;   // settled within the last settle interval
	target = u.workedTarget;
	feature = u.workedFeature;
	return true;
}

UnitId Walk::BuiltBy(UnitId target) const { return Valid(target) ? At(target).builtBy : NONE; }

void Walk::BuiltTargets(std::vector<UnitId>& out) const {
	out.clear();
	for (size_t i = 0; i < units.size(); ++i)
		if (units[i].builtBy != NONE) out.push_back(static_cast<UnitId>(i));
}

bool Walk::PaidOf(UnitId target, Amounts& out) const { return Valid(target) && paid.Of(target, out); }

bool Walk::CaptureProgress(UnitId target, float& out) const { return capture.Progress(target, out); }

bool Walk::WreckMult(int32_t feature, float& out) const {
	const auto it = wreckMult.find(feature);
	if (it == wreckMult.end()) return false;
	out = it->second;
	return true;
}

void Walk::PendingWrecks(std::vector<UnitId>& out) const {
	out.clear();
	for (const auto& entry : toWreck) out.push_back(entry.first);
}

} // namespace KT1::Core::BuildSteps
