/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: cancel and decay (Cancel.h). Float operations in the Lua's order (LuaNumber is a float).

#include "Cancel.h"
#include "Game/KT1/Core/Common/EcoScale.h"

#include <algorithm>
#include <utility>

namespace KT1::Core::EconomyRules::Cancel {

namespace {

constexpr int MASS = 0;
constexpr int ENERGY = 1;

} // namespace

void Cancels::Reset(Settings values, std::vector<DefInput> inputs) {
	settings = values;
	defs = std::move(inputs);
	builders.clear();
	unfinished.clear();
	fastLoss.clear();
	cancelling.clear();
	for (std::set<UnitId>& f : flags) f.clear();
	refunded.clear();
	worked.clear();
	seeded = false;
}

const DefInput* Cancels::Def(int def) const {
	return (def >= 0 && static_cast<size_t>(def) < defs.size()) ? &defs[def] : nullptr;
}

void Cancels::Created(UnitId unit, int def, World& world) {
	const DefInput* d = Def(def);
	if (d != nullptr && d->builder) builders.insert(unit);
	if (world.BeingBuilt(unit)) unfinished.insert(unit);
}

void Cancels::Finished(UnitId unit, World& world) {
	unfinished.erase(unit);
	flags[Index(Flag::Abandoned)].erase(unit);
	// The last build pulse can complete a frame before the next decay pass.
	const auto it = fastLoss.find(unit);
	if (it == fastLoss.end()) return;
	const float loss = it->second;
	fastLoss.erase(it);
	Health h;
	if (world.Read(unit, h) && h.health > 0)
		world.Decay(unit, std::min(h.maxHealth, h.health + loss), h.build);
}

void Cancels::Destroyed(UnitId unit) {
	fastLoss.erase(unit);
	builders.erase(unit);
	unfinished.erase(unit);
	cancelling.erase(unit);          // REQ ECO-016 R4: no refund
}

UnitId Cancels::Command(UnitId factory, int def, int command, bool right, bool shift, bool ctrl, bool alt,
	World& world) {
	const DefInput* d = Def(def);
	if (command >= 0 || d == nullptr || !d->factory || !right) return NONE;
	const UnitId item = world.Building(factory);
	if (item == NONE || world.Def(item) != -command) return NONE;
	const int queued = world.Queued(factory, command);
	// the engine takes Shift and Ctrl multiples of a kind from the back, Alt from the front: the running item goes with
	// them when the order reaches it
	const int take = Take(shift, ctrl, settings.takeShift, settings.takeCtrl);
	if (!alt && queued > take) return NONE;
	cancelling[item] = {factory, world.Frame()};
	FactoryCancelled(item);      // REQ ECO-016 R4: nothing is returned for it
	return item;
}

Outcome Cancels::Confirm(UnitId unit, int frame, World& world) {
	const auto it = cancelling.find(unit);
	if (it == cancelling.end() || frame < it->second.frame + settings.confirmSteps) return Outcome::NotDue;
	const UnitId factory = it->second.factory;
	cancelling.erase(it);
	if (!world.Valid(unit)) return Outcome::Gone;
	if (world.Building(factory) != unit) {
		Health h;
		if (world.Read(unit, h) && h.build < 1) {
			world.Destroy(unit);     // call-ins run here and ask NoRefund and Forget
			return Outcome::Destroyed;
		}
	}
	flags[Index(Flag::FactoryCancel)].erase(unit);       // the cancel did not take, or the unit is finished
	return Outcome::Kept;
}

void Cancels::DecayBegin(std::span<const UnitId> targets, World& world) {
	if (!seeded) {                                       // the units that were there already
		seeded = true;
		scratch.clear();
		world.AllUnits(scratch);
		for (const UnitId u : scratch) Created(u, world.Def(u), world);
	}
	worked.clear();
	for (const UnitId b : builders) {
		const UnitId t = world.Building(b);
		if (t != NONE) worked.insert(t);
	}
	worked.insert(targets.begin(), targets.end());
	for (const UnitId u : worked) flags[Index(Flag::Abandoned)].erase(u);
}

bool Cancels::DecayOne(UnitId unit, World& world, int elapsedSteps) {
	if (unfinished.count(unit) == 0) return false;
	Health h;
	if (!world.Read(unit, h) || !(h.build > 0 && h.build < 1)) return false;
	const auto it = fastLoss.find(unit);
	const float previous = it == fastLoss.end() ? 0.0f : it->second;
	if (worked.count(unit) != 0) {
		if (it != fastLoss.end()) {
			fastLoss.erase(it);
			if (h.health > 0) world.Decay(unit, std::min(h.maxHealth, h.health + previous), h.build);
		}
		return false;
	}
	const DefInput* d = Def(world.Def(unit));
	if (d == nullptr) return false;   // PARITY:10-089 (owner 2026-12-13): every unfinished unit not worked on decays, factories included
	flags[Index(Flag::Abandoned)].insert(unit);
	// PARITY:02-110 natural decay still removes work. The fast component only removes HP,
	// compensating for the progress loss already applied by this pass (C-ECO-R8).
	const bool perDef = d->buildTime > 0;   // DS-000028
	const float natural = NaturalPerSecond(Eco().MassOut(d->metal), Eco().EnergyOut(d->energy), d->buildTime, settings.decayPerSecond) * settings.decaySteps / settings.stepsPerSecond;
	const float build = std::max(0.0f, h.build - natural);
	const float base = perDef ? DecayedHealth(h.health + previous, h.maxHealth, h.build - build, build)
	                          : std::min(h.health + previous, build * h.maxHealth);
	// 02-091. A zero-progress frame would be skipped by all later passes.
	// Keep the abandoned flag visible to destruction and refund callbacks.
	if (build <= 0.0f || base <= 0.0f) {   // DS-000028: FAF OnDecayed also fires when health reaches 0
		fastLoss.erase(unit);
		world.Destroy(unit);
		return true;
	}
	const float steps = elapsedSteps > 0 ? static_cast<float>(elapsedSteps) : settings.decaySteps;
	const float extra = d->fastPerSecond * steps / settings.stepsPerSecond - natural;
	if (h.build < d->fastBelow && extra > 0) {
		const float loss = previous + extra * h.maxHealth;
		if (loss >= base) {
			fastLoss.erase(unit);
			world.Destroy(unit);   // raises Destroyed synchronously, as for factory cancels
			return true;
		}
		fastLoss[unit] = loss;
		world.Decay(unit, base - loss, build);
	} else {
		if (it != fastLoss.end()) fastLoss.erase(it);
		world.Decay(unit, base, build);
	}
	return true;
}

void Cancels::Decay(std::span<const UnitId> targets, World& world, int elapsedSteps) {
	DecayBegin(targets, world);
	const std::vector<UnitId> sites(unfinished.begin(), unfinished.end());
	for (const UnitId u : sites) DecayOne(u, world, elapsedSteps);
}

bool Cancels::NoRefund(UnitId unit) const {
	if (Has(Flag::FactoryCancel, unit)) return true;                     // REQ ECO-016 R4
	// REQ ECO-016 R3, R5 (PARITY:10-089, owner 2026-12-13): an abandoned site and a player's cancelled site return nothing
	return Has(Flag::Abandoned, unit) || Has(Flag::Cancelled, unit);
}

void Cancels::Forget(UnitId unit) {
	for (std::set<UnitId>& f : flags) f.erase(unit);
}

void Cancels::CreditStore(int team, int resource, float amount, World& world) {
	if (!(amount > 0)) return;
	float stored = 0;
	float storage = 0;
	if (world.Store(team, resource, stored, storage)) world.SetStore(team, resource, std::min(storage, stored + amount));
}

void Cancels::Count(int team, float m, float e, World& world) {
	Refunded& r = refunded[team];
	r.m = r.m + m;
	r.e = r.e + e;
	world.Total(team, r);
}

void Cancels::Credit(int team, float m, float e, World& world) {
	CreditStore(team, MASS, m, world);
	CreditStore(team, ENERGY, e, world);
	Count(team, m, e, world);
}

const Refunded* Cancels::TotalOf(int team) const {
	const auto it = refunded.find(team);
	return it == refunded.end() ? nullptr : &it->second;
}

UnitRefund Cancels::RefundUnit(UnitId unit, bool tracked, bool apply, World& world) {
	UnitRefund r;
	if (!world.Valid(unit)) return r;
	// the economy returns what it tracked when the unit goes with no attacker: never paid twice
	if (tracked) {
		r.answer = true;
		return r;
	}
	Health h;
	if (!world.Read(unit, h) || h.build <= 0 || h.build >= 1) return r;
	const DefInput* d = Def(world.Def(unit));
	if (d == nullptr) return r;
	// REQ ECO-016 R5 (PARITY:10-089, owner 2026-12-13; replaces BLD-REFUND progress x cost): a cancelled site returns
	// nothing, so the answer is yes and nothing is paid
	r.answer = true;
	r.team = world.Team(unit);
	(void)apply;
	return r;
}

bool Cancels::CancelSite(UnitId unit, std::optional<int> team, bool built, World& world) {
	const int owner = world.Team(unit);
	if (team.has_value() != (owner != NONE) || (team && *team != owner)) return false;
	const DefInput* d = Def(world.Def(unit));
	if (d == nullptr || d->canMove || d->factory || built) return false;
	Health h;
	if (!world.Read(unit, h) || h.build >= 1) return false;
	flags[Index(Flag::Cancelled)].insert(unit);
	return true;
}

} // namespace KT1::Core::EconomyRules::Cancel
