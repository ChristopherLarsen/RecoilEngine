/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see Ledger.h.

#include "Ledger.h"

#include <algorithm>

namespace KT1::Core::Economy {

void Ledger::Init(int32_t maxUnits) {
	units.assign(static_cast<size_t>(std::max<int32_t>(0, maxUnits)), {});
	producers.Init(maxUnits);
	upkeeps.Init(maxUnits);
}

void Ledger::Builder(UnitId unit, float rate) {
	if (Valid(unit) && !At(unit).hasRate) SetRate(unit, rate);
}

void Ledger::SetRate(UnitId unit, float rate) {
	if (!Valid(unit)) return;
	At(unit).rate = rate;
	At(unit).hasRate = true;
}

bool Ledger::Rate(UnitId unit, float& out) const {
	if (!Valid(unit) || !At(unit).hasRate) return false;
	out = At(unit).rate;
	return true;
}

void Ledger::Finished(UnitId unit, const DefEconomy& def) {
	if (!Valid(unit)) return;
	UnitEconomy& u = At(unit);
	u.def = def;
	if (def.Upkeeps()) {
		u.upkeep = Upkeep{};
		u.upkeep.perSecond = def.upkeep;
		u.hasUpkeep = true;
		upkeeps.Insert(unit);
	}
	if (def.Produces() || u.hasExtra) {
		u.producer = true;
		producers.Insert(unit);
	}
}

void Ledger::Destroyed(UnitId unit) {
	if (!Valid(unit)) return;
	producers.Erase(unit);
	upkeeps.Erase(unit);
	At(unit) = UnitEconomy{};
}

void Ledger::SetExtra(UnitId unit, Amounts perSecond) {
	if (!Valid(unit)) return;
	At(unit).extra = perSecond;
	At(unit).hasExtra = true;
}

void Ledger::SetAdjacency(UnitId unit, Factors factors) {
	if (Valid(unit)) At(unit).adjacency = factors;
}

void Ledger::SetProductionOff(UnitId unit, bool off) {
	if (Valid(unit)) At(unit).productionOff = off;
}

void Ledger::SetWorkSuspended(UnitId unit, bool suspended) {
	if (Valid(unit)) At(unit).workSuspended = suspended;
}

void Ledger::AddUpkeep(UnitId unit, Amounts perSecond) {
	if (!Valid(unit)) return;
	UnitEconomy& u = At(unit);
	if (!u.hasUpkeep) {
		u.upkeep = Upkeep{};
		u.hasUpkeep = true;
		upkeeps.Insert(unit);
	}
	u.upkeep.perSecond = {std::max(0.0f, u.upkeep.perSecond.m + perSecond.m), std::max(0.0f, u.upkeep.perSecond.e + perSecond.e)};
}

Factors Ledger::Adjacency(UnitId unit) const { return Valid(unit) ? At(unit).adjacency : Factors{}; }

Amounts Ledger::Booked(UnitId unit) const {
	if (!Valid(unit)) return {};
	const UnitEconomy& u = At(unit);
	if (u.def.infinite) return u.productionOff ? Amounts{} : u.dynamicProduction;   // SPC-014: adjacency and extra do not scale it; the cap is the cap
	// REQ ECO-002 R6: the upkeep share applies to the producer's bonus too, after adjacency.
	const float fed = u.feed >= 0 ? u.feed : !u.def.natural && u.hasUpkeep && u.upkeep.hasShare ? u.upkeep.share : 1.0f;
	const Amounts extra = u.hasExtra ? Amounts{u.extra.m * fed, u.extra.e * fed} : Amounts{};
	return Economy::Booked(u.def.production, u.def.engineMake, {u.adjacency.mass * fed, u.adjacency.energy * fed},
		extra, u.productionOff);
}

UnitRates Ledger::Rates(UnitId unit, float incomeScale, bool freeArmy) const {
	UnitRates out;
	if (!Valid(unit)) return out;
	const auto& u = At(unit);
	out.converter = u.def.converter;
	out.running = Produces(unit) && !u.productionOff;
	if (out.running) {
		const auto made = Booked(unit);
		out.made = {made.m * incomeScale, made.e * incomeScale};
	}
	out.used = u.displayDraw;
	if (UpkeepEnergy(unit, out.powerDemand) && u.upkeep.pay && !freeArmy) {
		const float share = u.upkeep.hasShare ? u.upkeep.share : 0.0f;
		out.upkeep = {u.upkeep.perSecond.m * share, out.powerDemand * share};
		out.used.m += out.upkeep.m;
		out.used.e += out.upkeep.e;
	}
	return out;
}

bool Ledger::UpkeepOn(UnitId unit) const {
	return Valid(unit) && !At(unit).workSuspended && At(unit).hasUpkeep && At(unit).upkeep.on;
}

bool Ledger::UpkeepShare(UnitId unit, float& out) const {
	if (!Valid(unit) || !At(unit).hasUpkeep || !At(unit).upkeep.hasShare) return false;
	out = At(unit).upkeep.share;
	return true;
}

bool Ledger::UpkeepEnergy(UnitId unit, float& out) const {
	if (!Valid(unit) || !At(unit).hasUpkeep) return false;
	out = At(unit).upkeep.perSecond.e * At(unit).adjacency.upkeep;
	return true;
}

bool Ledger::Produces(UnitId unit) const {
	if (!Valid(unit)) return false;
	const UnitEconomy& u = At(unit);
	return u.producer && (u.def.natural || !u.hasUpkeep || u.upkeep.on);
}

int32_t Ledger::BookedSettles(UnitId unit) const { return Valid(unit) ? At(unit).booked : 0; }

} // namespace KT1::Core::Economy
