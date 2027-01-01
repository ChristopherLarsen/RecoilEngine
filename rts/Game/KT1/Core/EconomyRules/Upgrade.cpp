/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: upgrades and enhancements (Upgrade.h). Float operations in the Lua's order (LuaNumber is a
// float).

#include "Upgrade.h"

#include "Game/KT1/Core/Common/Reach.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace KT1::Core::EconomyRules::Upgrade {

namespace {

constexpr int MASS = 0;
constexpr int ENERGY = 1;
// DESIGN (eco_upgrade.lua): the Lua's completion bound, 1 - 1e-9, which in its single precision is 1
constexpr float DONE_AT = 1.0f - 1e-9f;

} // namespace

const char* Reason(Refusal r) {
	switch (r) {
		case Refusal::Unfinished: return "upgrade_unfinished";
		case Refusal::PauseIdle: return "pause_idle";
		default: return "";
	}
}

const char* KindName(Kind k) { return k == Kind::Upgrade ? "upgrade" : "enhance"; }

void Upgrades::Reset(Settings values, const std::vector<DefInput>& inputs) {
	settings = std::move(values);
	tasks.clear();
	defs.assign(inputs.size(), DefUpgrade{});
	std::map<std::string, int> byName;
	for (size_t i = 0; i < inputs.size(); ++i) {
		if (!inputs[i].name.empty()) byName[inputs[i].name] = static_cast<int>(i);
	}
	for (size_t i = 0; i < inputs.size(); ++i) {
		const DefInput& in = inputs[i];
		DefUpgrade& d = defs[i];
		d.name = in.name;
		d.plant = in.plant;
		d.immediateUpgrade = in.immediateUpgrade;
		d.queueUnbuilt = in.queueUnbuilt;
		d.differential = in.differential;
		d.enhanceWork = in.enhanceWork;
		d.enhanceUpkeep = in.enhanceUpkeep;
		d.extractor = in.extractor;
		d.buildDistance = in.buildDistance;
		d.buildTime = in.buildTime;
		d.metal = in.metal;
		d.energy = in.energy;
		// A plant can retain its production queue only on another plant.
		if (in.plant && in.supportTo) {
			const auto support = byName.find(*in.supportTo);
			if (support != byName.end() && inputs[support->second].plant) d.support = support->second;
		}
		if (!in.upgradeTo) continue;
		const auto it = byName.find(*in.upgradeTo);
		if (it != byName.end() && (!in.plant || inputs[it->second].plant)) d.to = it->second;
	}
	// upgrade-only: a target a resolved upgrade makes that no builder lists; invalid links and
	// unresolved names left no `to` above, so they make none
	for (size_t i = 0; i < defs.size(); ++i) {
		const int to = defs[i].to;
		if (to == NONE || inputs[static_cast<size_t>(to)].listed) continue;
		defs[static_cast<size_t>(to)].upgradeOnly = true;
	}
}

const DefUpgrade* Upgrades::Def(int def) const {
	return (def >= 0 && static_cast<size_t>(def) < defs.size()) ? &defs[def] : nullptr;
}

bool Upgrades::UpgradeOnly(int def) const {
	const DefUpgrade* d = Def(def);
	return d != nullptr && d->upgradeOnly;
}

std::vector<int> Upgrades::UpgradeOnlyDefs() const {
	std::vector<int> out;
	for (size_t i = 0; i < defs.size(); ++i) {
		if (defs[i].upgradeOnly) out.push_back(static_cast<int>(i));
	}
	return out;
}

const Task* Upgrades::Find(UnitId unit) const {
	const auto it = tasks.find(unit);
	return it == tasks.end() ? nullptr : &it->second;
}

void Upgrades::Created(UnitId unit, int def, World& world) {
	const DefUpgrade* d = Def(def);
	if (d == nullptr) return;
	if (d->to != NONE) {
		world.Button(unit, settings.upgradeCommand, settings.upgradeName, settings.upgradeAction,
			settings.upgradeTip + defs[d->to].name);
	}
	if (d->enhanceWork) {
		world.Button(unit, settings.enhanceCommand, settings.enhanceName, settings.enhanceAction, settings.enhanceTip);
	}
}

// PARITY:lua.nx2 StructureUnit.lua UpgradingState: a structure works on while it upgrades. Production, radar, sonar, omni, shield
// and upkeep all go on; nothing there switches one off, and only the weapon, production, generic and special buttons go away.
// Our own window has a radar on at 20 + 60 energy a second (WINDOW-2026-11-12-B, U4). BLD-003 v4 R4 (proposed design) said
// "no coverage". Still said to the unit at each change: a save made in the middle of an upgrade under that rule holds it suspended.
void Upgrades::State(UnitId unit, float state, World& world) {
	world.State(unit, Param::State, state);
	world.Suspend(unit, false);
	world.State(unit, Param::Ahead, 0.0f);
	if (state != STATE_RUNNING) world.State(unit, Param::Progress, 0.0f);
}

void Upgrades::Start(UnitId unit, Kind kind, World& world, bool support) {
	const DefUpgrade* d = Def(world.Def(unit));
	if (d == nullptr) return;
	Task t;
	t.serial = ++serial;
	t.kind = kind;
	t.start = world.Frame();
	if (kind == Kind::Upgrade) {
		const DefUpgrade* to = Def(support ? d->support : d->to);
		if (to == nullptr) return;
		t.target = support ? d->support : d->to;                       // REQ ECO-011 R2: the target's cost
		t.work = to->buildTime;
		t.m = to->metal;
		t.e = to->energy;
		// PARITY (nx2 game.lua GetConstructEconomyModel): a target flagged differential costs its mass and energy less the
		// source's, not below 0; the work (build time) is the target's whole, never a difference
		if (to->differential) {
			t.m = std::max(to->metal - d->metal, 0.0f);
			t.e = std::max(to->energy - d->energy, 0.0f);
		}
	} else {
		if (!d->enhanceWork) return;
		t.work = *d->enhanceWork;
	}
	tasks[unit] = t;
	world.Started(unit, t);
	State(unit, STATE_RUNNING, world);
	if (kind == Kind::Upgrade) world.Offer(unit, t.target);
}

// PARITY (faf-re CUnitUpgradeTask dtor, owner 2026-12-19): a cancelled upgrade returns nothing; the engine destroys the
// partly built unit and the resources already drawn stay spent. Replaces BLD-REFUND (progress x cost).
std::optional<Refund> Upgrades::Return(UnitId, const Task&, World&) {
	return std::nullopt;
}

bool Upgrades::Taken(UnitId unit, World& world) {
	if (tasks.erase(unit) == 0) return false;
	State(unit, STATE_NONE, world);
	world.Offer(unit, NONE);
	return true;
}

bool Upgrades::Carried(UnitId unit, bool shareUpgrades, World& world) {
	// PARITY:15-037, FAF lua/SimUtils.lua:201-231 and 346-353: a structure given away mid-upgrade gets the upgrade
	// re-issued at the same fraction (one free tick), then is paused; at <= 5 % or under ShareUntilDeath it is lost.
	// Here the task itself is kept with its progress, which is already paid; the caller pauses the unit.
	const auto it = tasks.find(unit);
	if (it == tasks.end()) return false;
	if (!KeepsOnGift(it->second.kind == Kind::Upgrade, it->second.progress, shareUpgrades)) {
		Taken(unit, world);                                           // lost, unrefunded, as the original's
		return false;
	}
	// A previously queued grant belongs to the old army: a new serial turns it away.
	it->second.serial = ++serial;
	world.State(unit, Param::Progress, it->second.progress);
	return true;
}

Answer Upgrades::Command(UnitId unit, int def, int command, bool right, bool internal, std::optional<float> want,
	World& world, bool shift, bool priorWork) {
	Answer a;
	const DefUpgrade* d = Def(def);
	const auto task = tasks.find(unit);
	const bool running = task != tasks.end();
	const auto cancel = [&]() {
		a.refund = Return(unit, task->second, world);
		tasks.erase(unit);
		State(unit, STATE_NONE, world);
		world.Offer(unit, NONE);
	};
	if (command == settings.upgradeCommand && d != nullptr && d->to != NONE) {
		if (right) {
			if (running) cancel();
		} else if (!running) {
			float built = 0;
			// REQ BLD-003 R3: a structure under construction cannot be upgraded; 11-125: a flagged def queues it
			// (PARITY:faf-re Sim.cpp), and its cost waits for the finish (CostOf)
			if (!d->queueUnbuilt && world.Built(unit, built) && built < 1) {
				a.allowed = false;
				a.refusal = Refusal::Unfinished;
				return a;
			}
			// 10-082 immediate upgrade: a plain order on a flagged def clears the whole queue first; Shift queues as before
			// A shifted hive command behind other work stays in the real queue.
			// CommandFallback starts it when that work has finished.
			if (d->immediateUpgrade && shift && priorWork) return a;
			if (d->immediateUpgrade && !shift) world.Clear(unit);
			Start(unit, Kind::Upgrade, world, d->support != NONE && want == static_cast<float>(d->support));
			const auto made = tasks.find(unit);
			if (want && made != tasks.end() && *want != static_cast<float>(made->second.target)) {
				made->second.chainTo = want;
				world.Chained(unit, *want);
			}
		} else if (d->immediateUpgrade && task->second.kind == Kind::Upgrade && want
			&& *want != static_cast<float>(task->second.target)) {
			// already upgrading: the later step is chained on, nothing is cleared or restarted (10-082)
			task->second.chainTo = want;
			world.Chained(unit, *want);
		}
		a.allowed = false;
	} else if (command == settings.enhanceCommand && d != nullptr && d->enhanceWork) {
		if (!running) Start(unit, Kind::Enhance, world);
		a.allowed = false;
	} else if (command == settings.waitCommand && d != nullptr && d->extractor && !running && !internal) {
		a.allowed = false;
		a.refusal = Refusal::PauseIdle;
	} else if (command == settings.guardCommand && running && d != nullptr && d->plant && task->second.kind == Kind::Upgrade
		&& task->second.target != d->support) {
		// BLD-MECH-3 (PARITY:FAF FactoryUnit.lua OnStartBuild): a factory's HQ upgrade takes away its own Guard while it
		// runs, so assisting cannot cancel it; a support-factory upgrade keeps it. Refused silently, as a missing button.
		a.allowed = false;
	} else if (command == settings.stopCommand && running && !(internal && task->second.kind == Kind::Upgrade)) {
		// PARITY:15-037: the owner-change cleanup's own stop (OrderRules ChangedOwner) must not cancel an upgrade that Carried
		// kept, at whatever progress; a player's stop cancels it.
		cancel();
	}
	return a;
}

const Task* Upgrades::Visit(UnitId unit, World& world) {
	const auto it = tasks.find(unit);
	if (it == tasks.end()) return nullptr;
	if (!world.Alive(unit)) {
		tasks.erase(it);
		return nullptr;
	}
	return &it->second;
}

// a builder of the same or an allied army that guards the unit, free for its upgrade; the gap between them and its reach
bool Upgrades::Serves(UnitId b, UnitId unit, const Point& at, World& world, float& gap, float& reach) const {
	if (b == unit || !world.Allied(world.Team(unit), world.Team(b))) return false;
	if (!world.Guards(b, unit, settings.assistLook)) return false;
	float built = 0;
	if (!world.Alive(b) || !world.Built(b, built) || built < 1 || Find(b) != nullptr) return false;
	Point from;
	if (!world.Position(b, from)) return false;
	const DefUpgrade* d = Def(world.Def(b));
	// PARITY:faf-re CUnitRepairTask: the gap between the bodies against the build distance (Core/Common/Reach.h)
	reach = d != nullptr ? d->buildDistance : 0.0f;
	gap = Reach::Gap(from.x - at.x, from.z - at.z, world.Side(b), world.Side(unit));
	return true;
}

bool Upgrades::Helps(UnitId builder, UnitId unit, World& world) const {
	const Task* t = Find(unit);
	float built = 0, gap = 0, reach = 0;
	Point at;
	if (t == nullptr || t->progress >= 1 || !world.Alive(unit) || !world.Built(unit, built) || built < 1) return false;
	if (!UpgradeRuns(world.Producing(unit)) || !world.Position(unit, at)) return false;
	return Serves(builder, unit, at, world, gap, reach) && Reach::Starts(gap, reach);
}

// REQ ECO-006 R3, BLD-003 R7: builders of the same or an allied army guarding the unit
void Upgrades::Assist(UnitId unit, World& world, std::vector<UnitId>& builders) {
	builders.clear();
	Point at;
	if (!world.Position(unit, at)) return;
	near.clear();
	world.Near(at, settings.assistRadius, near);
	for (const UnitId b : near) {
		float gap = 0, reach = 0;
		if (!Serves(b, unit, at, world, gap, reach)) continue;
		const bool inReach = Reach::Starts(gap, reach);
		if (inReach) builders.push_back(b);
		const auto it = tasks.find(unit);
		if (it == tasks.end()) continue;
		Task& t = it->second;
		t.assistSteps += inReach ? 1 : 0;
		t.guardSteps += 1;
		t.maxAssistDist = std::max(t.maxAssistDist, gap - reach);
	}
}

bool Upgrades::CostOf(UnitId unit, float rate, std::optional<float> fixedSeconds, World& world, Cost& out, float pending) const {
	const Task* t = Find(unit);
	if (t == nullptr) return false;
	float built = 0;
	if (world.Built(unit, built) && built < 1) return false;     // 11-125: a queued upgrade starts once built
	if (!UpgradeRuns(world.Producing(unit))) return false;     // DS-000018
	float part = rate / t->work / settings.stepsPerSecond;       // REQ ECO-011 R1
	out.team = world.Team(unit);
	if (fixedSeconds) part = 1.0f / (*fixedSeconds * settings.stepsPerSecond);   // a fixed-time army (development)
	// Several simulation steps may ask before settlement. Never charge twice for
	// the last fraction. A transferred upgrade already at completion still needs its grant.
	const float remaining = std::max(0.0f, 1.0f - t->progress - pending);
	if (remaining == 0 && pending > 0) return false;
	part = std::min(part, remaining);
	out.serial = t->serial;
	out.part = part;
	out.m = t->m * part;                                          // REQ ECO-011 R2
	out.e = t->e * part;
	return true;
}

Granted Upgrades::Grant(UnitId unit, uint32_t asked, float part, float share, World& world, bool replaceReady) {
	Granted g;
	const auto it = tasks.find(unit);
	if (it == tasks.end() || it->second.serial != asked) return g;
	Task& t = it->second;
	g.live = true;
	// math.min(1, x): 1 unless x < 1 (a task of no work and no rate gives no number, and is done)
	t.progress = std::min(1.0f, t.progress + part * share);
	world.State(unit, Param::Progress, t.progress);
	t.share = share;
	g.task = t;
	// An unavailable replacement holds at full progress. UpgradeStep retries
	// it with a zero-cost grant, including after a save or transfer.
	if (t.progress >= DONE_AT && (t.kind != Kind::Upgrade || replaceReady)) {
		g.done = true;
		tasks.erase(it);
		State(unit, STATE_NONE, world);
	}
	return g;
}

std::optional<float> Upgrades::After(UnitId old, UnitId made, Kind kind, std::optional<float> chainTo, World& world) {
	const int next = made == NONE ? NONE : world.Def(made);
	const DefUpgrade* n = Def(next);
	if (chainTo && n != nullptr && static_cast<float>(next) != *chainTo && n->to != NONE) {
		Start(made, Kind::Upgrade, world);
		const auto it = tasks.find(made);
		if (it != tasks.end()) {
			it->second.chainTo = chainTo;
			world.Chained(made, *chainTo);
		}
	}
	if (kind != Kind::Enhance) return std::nullopt;
	const DefUpgrade* d = Def(world.Def(old));
	if (d == nullptr || !d->enhanceUpkeep || !(*d->enhanceUpkeep > 0)) return std::nullopt;
	world.AddUpkeep(old, *d->enhanceUpkeep);                      // REQ ECO-002 R5: while installed
	return d->enhanceUpkeep;
}

} // namespace KT1::Core::EconomyRules::Upgrade
