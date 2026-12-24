/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: EconomyApi.h.

#include "EconomyApi.h"

#include "EconomySystem.h"
#include "Game/KT1/Host/Check.h"
#include "Sim/Misc/TeamHandler.h"

namespace KT1::Economy {

namespace {

namespace CE = Core::Economy;

// a write of a caller that may write, on a live system
System* Writer() {
	System* system = Live();
	return (system != nullptr && Check::MayWrite()) ? system : nullptr;
}

// a setter's change about `unit`, applied by a caller that may write
template<class Fill> void Set(CE::Op op, int unit, Fill&& fill) {
	if (System* system = Writer()) {
		CE::Input in = System::Change(op, unit);
		fill(in);
		system->Do(in);
	}
}

} // namespace

bool Active() { return Live() != nullptr; }

bool ReadRates(int unit, CE::UnitRates& out) {
	System* system = Live();
	if (system == nullptr) return false;
	const auto& ledger = system->Core().Units();
	if (!ledger.Valid(unit)) return false;
	const auto& u = ledger.At(unit);
	if (!u.producer && !u.hasUpkeep && !u.hasRate && u.displayDraw.m == 0 && u.displayDraw.e == 0) return false;
	const auto& world = system->World();
	const int team = world.Team(unit);
	if (!teamHandler.IsValidTeam(team)) return false;
	out = ledger.Rates(unit, world.IncomeScale(team), world.Free(team));
	return true;
}

ConsumerId AddConsumer(const char*, void* self, GrantFn grant) {
	System* system = Running();
	return system != nullptr ? system->AddConsumer(self, grant) : LUA_CONSUMER;
}

void Request(const SimContext&, int team, CE::Amounts amount, ConsumerId consumer, int unit, uint32_t tag) {
	System* system = Writer();
	if (system != nullptr && consumer != LUA_CONSUMER) system->Request(team, amount, consumer, unit, tag);
}

void Gain(const SimContext&, int team, CE::Amounts amount) {
	System* system = Writer();
	if (system == nullptr) return;
	system->Gain(team, CE::MASS, amount.m);
	system->Gain(team, CE::ENERGY, amount.e);
}

CE::Amounts Stored(const SimContext&, int team) {
	System* system = Live();
	return (system != nullptr && teamHandler.IsValidTeam(team)) ? system->World().Stored(team) : CE::Amounts{};
}

float Income(const SimContext&, int team, CE::Resource resource) {
	System* system = Live();
	return system != nullptr ? system->Core().Income(team, resource, system->World()) : 0.0f;
}

CE::Amounts RequestedRate(const SimContext&, int team) {
	System* system = Live();
	return system != nullptr ? system->Core().SpendOf(team).requested : CE::Amounts{};
}

CE::Amounts RequestedDrawn(const SimContext&, int team) {
	System* system = Live();
	return system != nullptr ? system->Core().RequestedDrawn(team) : CE::Amounts{};
}

CE::Amounts OverflowGiven(const SimContext&, int team) {
	System* system = Live();
	return system != nullptr ? system->Core().OverflowGiven(team) : CE::Amounts{};
}

bool StoreDepleted(const SimContext&, int team) {
	System* system = Live();
	return system != nullptr && system->Core().Depleted(team);
}

float PowerFraction(const SimContext&, int team) {
	System* system = Live();
	return system != nullptr ? system->Core().PowerFraction(team) : 1.0f;
}

void SetBuildSpeed(const SimContext&, int unit, float speed) {
	Set(CE::Op::Rate, unit, [&](CE::Input& in) { in.rate = speed; });
}

float Rate(const SimContext&, int unit, float fallback) {
	System* system = Live();
	float rate = 0;
	return system != nullptr && system->Core().Units().Rate(unit, rate) ? rate : fallback;
}

void SetBase(const SimContext&, int team, CE::Amounts storage) {
	if (System* system = Writer()) system->SetBase(team, storage);
}

void AddExtra(const SimContext& context, int unit, CE::Amounts delta) {
	System* system = Writer();
	if (!system) return;
	const auto& ledger = system->Core().Units();
	if (!ledger.Valid(unit)) return;
	const auto& u = ledger.At(unit);
	if (u.hasExtra) {
		delta.m += u.extra.m;
		delta.e += u.extra.e;
	}
	SetExtra(context, unit, delta);
}

void SetExtra(const SimContext&, int unit, CE::Amounts perSecond) {
	Set(CE::Op::Extra, unit, [&](CE::Input& in) { in.amount = perSecond; });
}

void SetAdjacency(const SimContext&, int unit, float energy, float mass, float upkeep, float buildEnergy, float buildMass) {
	Set(CE::Op::Adjacency, unit, [&](CE::Input& in) { in.factors = {energy, mass, upkeep, buildEnergy, buildMass}; });
}

void DiscountBuild(int unit, float& mass, float& energy) {
	System* system = Live();
	if (system == nullptr || unit < 0) return;
	const CE::Factors f = system->Core().Units().Adjacency(unit);
	mass *= f.buildMass;
	energy *= f.buildEnergy;
}

void Adjacency(const SimContext&, int unit, float& energy, float& mass, float& upkeep) {
	System* system = Live();
	const CE::Factors f = system != nullptr ? system->Core().Units().Adjacency(unit) : CE::Factors{};
	energy = f.energy;
	mass = f.mass;
	upkeep = f.upkeep;
}

void SetProductionOff(const SimContext&, int unit, bool off) {
	Set(CE::Op::ProductionOff, unit, [&](CE::Input& in) { in.on = off; });
}

void SetWorkSuspended(const SimContext&, int unit, bool suspended) {
	Set(CE::Op::WorkSuspended, unit, [&](CE::Input& in) { in.on = suspended; });
}

void AddUpkeep(const SimContext&, int unit, CE::Amounts perSecond) {
	Set(CE::Op::Upkeep, unit, [&](CE::Input& in) { in.amount = perSecond; });
}

bool UpkeepBlocksWork(const SimContext&, int unit) {
	System* system = Live();
	if (system == nullptr || !system->Core().Units().Valid(unit)) return false;
	const auto& u = system->Core().Units().At(unit);
	return u.workSuspended || (u.hasUpkeep && !u.upkeep.on);
}

bool EnergyIntelOff(const SimContext&, int unit) {
	System* system = Live();
	if (system == nullptr || !system->Core().Units().Valid(unit)) return false;
	const auto& u = system->Core().Units().At(unit);
	const bool blocks = u.workSuspended || (u.hasUpkeep && !u.upkeep.on);
	return Core::Economy::EnergyIntelOff(blocks, u.hasUpkeep && u.upkeep.perSecond.e > 0, system->Core().Depleted(u.team));
}

bool FreeSensors(const SimContext&, int unit) {
	System* system = Live();
	if (system == nullptr || !system->Core().Units().Valid(unit)) return false;
	return system->Core().Units().At(unit).def.freeSensors;
}

bool FreeOmni(const SimContext&, int unit) {
	System* system = Live();
	if (system == nullptr || !system->Core().Units().Valid(unit)) return false;
	return system->Core().Units().At(unit).def.natural;   // the command units and their deputies (EconomySystem.cpp Read)
}

bool UpkeepOn(const SimContext&, int unit) {
	System* system = Live();
	return system != nullptr && system->Core().Units().UpkeepOn(unit);
}

bool UpkeepShare(const SimContext&, int unit, float& out) {
	System* system = Live();
	return system != nullptr && system->Core().Units().UpkeepShare(unit, out);
}

bool UpkeepEnergy(const SimContext&, int unit, float& out) {
	System* system = Live();
	return system != nullptr && system->Core().Units().UpkeepEnergy(unit, out);
}

float FieldScale(const SimContext&, int unit) {
	System* system = Live();
	return system != nullptr ? system->Core().FieldScale(unit) : 1.0f;
}

int BookedSettles(const SimContext&, int unit) {
	System* system = Live();
	return system != nullptr ? system->Core().Units().BookedSettles(unit) : 0;
}

} // namespace KT1::Economy
