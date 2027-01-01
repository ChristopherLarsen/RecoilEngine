/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: reclaiming features and units, the wreck orders and the readouts (ECO-008, MAP-001), in
// game_eco.lua's order of tests and float operations.

#include "Walk.h"
#include "Game/KT1/Core/Builders/RepairHold.h"

#include "Game/KT1/Core/Common/EcoScale.h"

#include <algorithm>

namespace KT1::Core::BuildSteps {

namespace {

constexpr float NOTHING = 1e-9f;     // DESIGN: the Lua's "none left" bound, in the original's amounts
constexpr float USED_UP = 1e-6f;     // DESIGN: the Lua's "used up" bound, in the original's amounts

} // namespace

void Walk::AddGain(int32_t team, float amount) {
	Team& t = TeamAt(team);
	t.gain = t.gain + amount;
	t.hasGain = true;
}

void Walk::AddGainE(int32_t team, float amount) {
	Team& t = TeamAt(team);
	t.gainE = t.gainE + amount;
	t.hasGainE = true;
}

// the readout "store full"
void Walk::Full(UnitId builder, int32_t team) {
	At(builder).fullNow = true;
	full.Insert(builder);
	++TeamAt(team).full;
}

// REQ ECO-008 v4 R1 to R3: bank both resources before settlement decides what can be shared.
bool Walk::ReclaimWreck(UnitId builder, int32_t feature, const FeatureFacts& f, int32_t now, World& world) {
	const int32_t team = world.Unit(builder).team;
	const float stored = world.Stored(team).m;
	const float room = std::max(0.0f, world.Storage(team).m - stored - TeamAt(team).gain);
	if (room <= Eco().Mass(NOTHING) && (f.left.m > Eco().Mass(USED_UP) || f.maxima.m > Eco().Mass(NOTHING))) Full(builder, team);
	auto value = wreckValue.find(feature);
	if (value == wreckValue.end()) value = wreckValue.emplace(feature, WreckValue(f.maxima, f.left)).first;
	const Amounts worth = value->second;
	Taken t;
	if (worth.m <= Eco().Mass(NOTHING) && worth.e <= Eco().Energy(NOTHING)) {
		world.ReclaimCue(builder, feature, true);
		world.DestroyFeature(feature);
		wreckValue.erase(feature);
		t.gone = true;
	} else {
		const auto own = wreckMult.find(feature);
		const float mult = (own != wreckMult.end()) ? own->second : values.wreckMult;
		t = WreckStep(worth, f.left, At(builder).wreckRate * StationShare(builder), values.reclaimFactor, mult, values.settlesPerSecond);
		if (t.gone) {
			world.ReclaimCue(builder, feature, true);
			world.DestroyFeature(feature);
			wreckValue.erase(feature);
			wreckMult.erase(feature);
		} else if (t.changed) {
			world.Note(Column::ReclaimLeft, feature, 0, t.left.m);
			world.Note(Column::ReclaimLeft, feature, 1, t.left.e);
			world.SetFeature(feature, t.left, t.progress, worth);
		}
	}
	if (t.gain.m > 0) AddGain(team, t.gain.m);
	if (t.gain.e > 0) AddGainE(team, t.gain.e);
	world.Reclaimed(builder, t.gain.m, t.gain.e);
	if (t.gone) Push({EventKind::Reclaimed, feature, builder, NONE, false, now});
	return t.gone;
}

// MAP-001 R3: a map prop gives mass at the reclaim rate and energy in proportion; one without mass pays its energy
bool Walk::ReclaimProp(UnitId builder, int32_t feature, const FeatureFacts& f, int32_t now, World& world) {
	const int32_t team = world.Unit(builder).team;
	const float stored = world.Stored(team).m;
	const float room = std::max(0.0f, world.Storage(team).m - stored - TeamAt(team).gain);
	const float rate = At(builder).rate * StationShare(builder);
	const float step = values.reclaimFactor * rate / values.settlesPerSecond;          // REQ ECO-008 R1
	const bool mass = f.left.m > Eco().Mass(USED_UP);
	const Taken t = PropStep(f.left, f.maxima, rate, values.reclaimFactor, PROP_TIME_MULT, values.settlesPerSecond);
	if (mass) {
		if (room <= Eco().Mass(NOTHING)) Full(builder, team);
		if (!(std::min(step, f.left.m) > 0)) return false;
		AddGain(team, t.gain.m);
	}
	if (t.gain.e > 0) AddGainE(team, t.gain.e);
	world.Reclaimed(builder, mass ? std::max(0.0f, t.gain.m) : 0.0f, std::max(0.0f, t.gain.e));
	if (t.gone) {
		world.ReclaimCue(builder, feature, true);
		world.DestroyFeature(feature);
		Push({EventKind::Reclaimed, feature, builder, NONE, false, now});
		return true;
	}
	world.Note(Column::ReclaimLeft, feature, 0, t.left.m);
	world.Note(Column::ReclaimLeft, feature, 1, t.left.e);
	world.SetFeature(feature, t.left, t.progress, f.maxima);
	return false;
}

// reclaimers by ascending feature, ties by unit id: with little room the lowest feature gives up its mass first
// KT1 hot
void Walk::FeatureWalk(int32_t now, World& world) {
	walk.assign(reclaimers.begin(), reclaimers.end());
	std::sort(walk.begin(), walk.end(), [this](UnitId a, UnitId b) {
		const int32_t fa = At(a).reclaimStep;
		const int32_t fb = At(b).reclaimStep;
		return (fa != fb) ? fa < fb : a < b;
	});
	// REQ ECO-008 R2: deletions are deferred. In this sorted walk the last
	// depleted feature cannot pay another builder during the same settle.
	int32_t depleted = NONE;
	for (const UnitId b : walk) {
		const int32_t feature = At(b).reclaimStep;
		if (feature == NONE || feature == depleted || world.Paused(b)) continue;   // REQ ECO-008 R5
		const FeatureFacts f = world.Feature(feature);
		if (!f.exists || !(At(b).rate > 0)) continue;
		if (!SetupDone(b, {WorkKind::Feature, feature}, false, now, world, Aim{true, f.x, f.z})) continue;
		// REQ ECO-008 v4 R1: a change to build speed applies to the next job. A pause does not end the job (R5): the set-up
		// it began with still stands.
		Unit& u = At(b);
		const bool same = u.workedFeature && u.workedTarget == feature
			&& (u.workedStep == now - values.settleSteps || u.workedStep >= latency.Since(b));
		if (!same) u.wreckRate = u.rate;
		MarkWorking(b, now, feature, true, world);
		const bool gone = f.prop ? ReclaimProp(b, feature, f, now, world) : ReclaimWreck(b, feature, f, now, world);
		if (gone) depleted = feature;
	}
}

void Walk::BeginUnitReclaim() {
	walk.clear();
	for (const auto& entry : unitReclaim) walk.push_back(entry.first);
	cursor = 0;
	stage = Stage::UnitReclaim;
}

// true: the caller marks the unit before it is destroyed
bool Walk::NextUnitReclaim(int32_t now, World& world, Pending& out) {
	while (cursor < walk.size()) {
		const UnitId builder = walk[cursor];
		const auto it = unitReclaim.find(builder);
		if (it != unitReclaim.end() && UnitReclaimOne(builder, it->second, now, world, out)) return true;
		++cursor;
	}
	return false;
}

// Only while the builder's current order is a reclaim. PARITY:faf-re CUnitReclaimTask TaskTick (Starting): the player's
// one-target order takes its unit; a guard helps to drain a finished one but never ends it. Another internal step takes an
// unfinished unit only. A pause does not stop it: the source asks for one only where the target is a prop (TASKSTATE_Complete,
// CUnitReclaimTask.cpp:698-726), so a paused builder goes on with a unit and holds at the wreck (ECO-008 v4 R5).
bool Walk::ReclaimAllowed(UnitId builder, UnitId target, const UnitFacts& facts, World& world, bool& ends) {
	if (Builders::ReclaimRefused(facts.airborne, facts.beingBuilt)) return false;
	const CommandFacts c = world.Order(builder);
	if (!c.any || !c.reclaim || c.params != 1 || c.first != static_cast<float>(target)) return false;
	// REQ ORD-004 v6 R5: the one-target reclaim a patrol gives counts as the player's
	const bool direct = !c.internal || c.patrol;
	ends = direct;
	return direct || (facts.exists && !facts.dead && (facts.beingBuilt || c.guard));   // ECO-019 v3: no area reclaim exists (ORD-010 v10 R3)
}

// PARITY: a unit somebody is building takes no reclaim (port 10-062). DESIGN: for every reclaimer, its own side too.
// A finished unit somebody repairs does take it: the source reads the mark only on a unit under construction
// (CUnitReclaimTask.cpp:456).
bool Walk::BeingBuilt(UnitId target, int32_t now) const {
	// A builder can still have a reclaim callback from before it changed jobs.
	// Use this settle's actual construction, including free fixed-time builds.
	if (At(target).fixedStep == now) return true;
	for (const Job& job : jobs)
		if (job.kind == JobKind::Build && job.target == target) return true;
	return false;
}

bool Walk::UnitReclaimOne(UnitId builder, UnitId target, int32_t now, World& world, Pending& out) {
	const float rate = At(builder).rate;
	const UnitFacts u = Valid(target) ? world.Unit(target) : UnitFacts{};
	bool ends = false;
	const bool allowed = ReclaimAllowed(builder, target, u, world, ends);
	if (!allowed || !u.exists || u.dead || target == builder || !(rate > 0) || u.noReclaim || !Def(u.def).reclaimable) return false;
	if (u.progress < 1 && BeingBuilt(target, now)) return false;
	const Place at = world.Where(target);
	if (!SetupDone(builder, {WorkKind::Unit, target}, false, now, world, Aim{true, at.x, at.z})) return false;
	const DefFacts& d = Def(u.def);
	const DefFacts& own = Def(DefOfBuilder(builder, world));
	const float mult = own.hasReclaimMult ? own.reclaimMult : values.unitReclaimMult;
	const float step = UnitReclaimStep(d.metal, d.energy, rate, values.unitReclaimFactor, mult,
		values.settlesPerSecond).step;
	MarkWorking(builder, now, target, false, world);
	if (u.progress < 1) {                               // unfinished: it pays that share of its cost, no wreck
		// PARITY:faf-re CUnitReclaimTask.cpp:670-673, 698-712: the share left is the lower of the progress and the health, so
		// what damage took pays nothing, and the health follows the share
		const float share = u.maxHealth > 0 ? std::min(u.progress, std::max(0.0f, u.health / u.maxHealth)) : u.progress;
		const float part = std::min(share, step);
		const float left = share - part;
		const int32_t team = world.Unit(builder).team;
		AddGain(team, d.metal * part);   // DS-000007: banked in full, as a wreck (settlement spends, shares or clamps it)
		AddGainE(team, d.energy * part);
		world.Reclaimed(builder, d.metal * part, d.energy * part);
		paid.Take(target, {d.metal, d.energy}, u.progress - left);
		if (left <= NOTHING) {
			waiting = target;
			waitingBuilder = builder;
			waitingFinished = false;
			stage = Stage::UnitDestroy;
			out = {Await::Remove, target, NONE};
			return true;
		}
		const float health = u.maxHealth * left;
		world.Note(Column::BuildProgress, target, 0, left);
		world.Note(Column::Health, target, 0, health);
		world.SetBuild(target, health, left);
	} else {
		// PARITY:faf-re CUnitReclaimTask TaskTick (Starting): a finished unit's health is drained and pays nothing. At the end it
		// goes without a blast and leaves its ordinary wreck at no overkill, which the same order goes on to reclaim: the wreck's
		// share of the cost at the wreck's pace. Paying the whole cost meanwhile (port 02-114) was read from the scripts alone.
		// DS-000118: the original adds the target's regeneration to the drain, so reclaim time holds against self-heal
		const float health = u.health - u.maxHealth * step - u.regenPerSecond / values.settlesPerSecond;
		if (health <= USED_UP) {
			if (!ends) return false;   // a guard leaves the last of it to the builder with the order
			toWreck[target].push_back(builder);
			waiting = target;
			waitingBuilder = builder;
			waitingFinished = true;
			stage = Stage::UnitDestroy;
			out = {Await::Reclaimed, target, NONE};
			return true;
		}
		world.Note(Column::Health, target, 0, health);
		world.SetHealth(target, health);
	}
	return false;
}

void Walk::UnitDestroy(int32_t now, World& world) {
	const UnitId target = waiting;
	const UnitId builder = waitingBuilder;
	const bool finished = waitingFinished;
	world.ReclaimCue(builder, target, false);
	world.DestroyReclaimed(target);
	Push({EventKind::UnitReclaimed, target, builder, NONE, finished, now});
	++cursor;
	stage = Stage::UnitReclaim;
}

// the order goes on to the wreck once it is made; no wreck: nothing more
void Walk::GiveWreckOrders(World& world) {
	walk.clear();
	for (const auto& entry : toWreck) walk.push_back(entry.first);
	for (const UnitId target : walk) {
		const auto answer = wrecks.find(target);
		if (answer == wrecks.end() || !answer->second.made) continue;
		const int32_t feature = answer->second.feature;
		if (feature != NONE) {
			for (const UnitId b : toWreck[target]) {
				if (world.Unit(b).exists && world.Feature(feature).exists) world.ReclaimOrder(b, feature);
			}
		}
		toWreck.erase(target);
	}
	wrecks.clear();
}

// KT1 hot
void Walk::Readouts(int32_t now, World& world) {
	walk.assign(shownFull.begin(), shownFull.end());
	for (const UnitId id : walk) {
		if (At(id).fullNow) continue;
		At(id).fullSent = false;
		shownFull.Erase(id);
		world.UnitValue(id, Param::ReclaimFull, 0);
	}
	for (const UnitId id : full) {
		if (At(id).fullSent) continue;
		At(id).fullSent = true;
		shownFull.Insert(id);
		world.UnitValue(id, Param::ReclaimFull, 1);
	}
	walk.assign(shownWork.begin(), shownWork.end());
	for (const UnitId id : walk) {                      // a job that stopped: back to 100
		if (At(id).workSeen >= now - values.settleSteps) continue;
		At(id).workSent = static_cast<int16_t>(NONE);
		At(id).workSeen = NONE;
		shownWork.Erase(id);
		world.Note(Column::WorkPct, id, 0, 100.0f);     // DESIGN: a whole job
		world.UnitValue(id, Param::WorkPct, 100.0f);    // DESIGN: a whole job
	}
	for (const UnitId id : holding) {
		const Hold hold = At(id).holdNow;
		if (At(id).holdSent == hold) continue;
		At(id).holdSent = hold;
		shownHold.Insert(id);
		world.Note(Column::HoldReason, id, 0, static_cast<float>(hold));
		world.UnitValue(id, Param::HoldReason, static_cast<float>(hold));
	}
	walk.assign(shownHold.begin(), shownHold.end());
	for (const UnitId id : walk) {
		if (At(id).holdNow != FREE) continue;
		At(id).holdSent = FREE;
		shownHold.Erase(id);
		world.Note(Column::HoldReason, id, 0, 0);
		world.UnitValue(id, Param::HoldReason, 0);
	}
	TeamReadouts(now, world);
}

// the economy bar's reclaim income, this second and in total
void Walk::TeamReadouts(int32_t now, World& world) {
	for (size_t i = 0; i < teams.size(); ++i) {
		const int32_t team = static_cast<int32_t>(i);
		Team& t = teams[i];
		const float mass = t.hasGain ? t.gain : 0.0f;
		const float energy = t.hasGainE ? t.gainE : 0.0f;
		const float rate = mass * values.settlesPerSecond;
		const float powerRate = energy * values.settlesPerSecond;
		t.total = t.total + mass;
		t.totalE = t.totalE + energy;
		if (rate != world.TeamValue(team, Param::ReclaimRateM)) world.SetTeamValue(team, Param::ReclaimRateM, rate, true);
		if (powerRate != world.TeamValue(team, Param::ReclaimRateE)) world.SetTeamValue(team, Param::ReclaimRateE, powerRate, true);
		if (t.full != t.fullSent) {
			t.fullSent = t.full;
			world.SetTeamValue(team, Param::ReclaimFullTeam, static_cast<float>(t.full), false);
		}
		// Publish each gain with its rate, retaining the periodic refresh for idle teams.
		const bool refresh = now % values.stepsPerSecond == 0;
		if (refresh || mass != 0) world.SetTeamValue(team, Param::ReclaimTotalM, t.total, false);
		if (refresh || energy != 0) world.SetTeamValue(team, Param::ReclaimTotalE, t.totalE, false);
	}
}

} // namespace KT1::Core::BuildSteps
