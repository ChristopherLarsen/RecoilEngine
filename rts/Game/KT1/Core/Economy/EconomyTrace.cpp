/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see EconomyTrace.h. Field by field, one writer and one reader each: no struct copies.

#include "EconomyTrace.h"

#include <algorithm>
#include <cstddef>

namespace KT1::Core::Economy {

namespace {

constexpr int32_t MAX_TRACE_UNITS = 1 << 20;   // DESIGN: a larger cap in a trace is a damaged file
constexpr int32_t MAX_TRACE_TEAMS = 1 << 10;   // DESIGN: as above
constexpr size_t UNIT_LISTS = 2;              // DESIGN: a unit is listed as a producer and as an upkeep unit

void PutBool(Trace::Bytes& b, bool v) { b.Put(static_cast<uint8_t>(v ? 1 : 0)); }
bool GetBool(Trace::ByteReader& b) { return b.Get<uint8_t>() != 0; }

void PutPair(Trace::Bytes& b, Amounts a) {
	b.Put(a.m);
	b.Put(a.e);
}

Amounts GetPair(Trace::ByteReader& b) {
	Amounts a;
	a.m = b.Get<float>();
	a.e = b.Get<float>();
	return a;
}

// every field of the step values, in one order for both directions
template<class V, class Fn> void EachValue(V& v, Fn&& fn) {
	fn(v.settlesPerSecond);
	fn(v.stepsPerSettle);
	fn(v.stepsPerSecond);
	fn(v.powerWindowSeconds);
	fn(v.fieldRestartSeconds);
	fn(v.stallRestartSeconds);
	fn(v.spendSeconds);
	fn(v.fieldStep);
	fn(v.accountingUnit);
	fn(v.energyReturn.ratio);
	fn(v.energyReturn.largeStore);
	fn(v.energyReturn.amount);
}

void PutValues(Trace::Bytes& b, const StepValues& v) {
	EachValue(v, [&](const auto& x) { b.Put(x); });
}

void GetValues(Trace::ByteReader& b, StepValues& v) {
	EachValue(v, [&](auto& x) { x = b.Get<std::remove_reference_t<decltype(x)>>(); });
}

// Keep the former infinite flag byte compatible with recordings made before
// the converter switch was recorded. A converter must replay its auto-pause.
constexpr uint8_t INFINITE_PRODUCTION = 1;
constexpr uint8_t CONVERTER = 2;
constexpr uint8_t NATURAL_PRODUCTION = 4;

template<class D, class Fn> void EachDefValue(D& d, Fn&& fn) {
	fn(d.production.m);
	fn(d.production.e);
	fn(d.engineMake.m);
	fn(d.engineMake.e);
	fn(d.upkeep.m);
	fn(d.upkeep.e);
	fn(d.radar);
	fn(d.sonar);
	fn(d.restartDelay);
}

} // namespace

void Apply(EconomyStep& step, const Input& in) {
	Ledger& units = step.Units();
	switch (in.op) {
		case Op::Builder: units.Builder(in.unit, in.rate); break;
		case Op::Finished: units.Finished(in.unit, in.def); break;
		case Op::Destroyed: step.Destroyed(in.unit); break;
		case Op::Rate: units.SetRate(in.unit, in.rate); break;
		case Op::Extra: units.SetExtra(in.unit, in.amount); break;
		case Op::Adjacency: units.SetAdjacency(in.unit, in.factors); break;
		case Op::ProductionOff: units.SetProductionOff(in.unit, in.on); break;
		case Op::WorkSuspended: units.SetWorkSuspended(in.unit, in.on); break;
		case Op::Upkeep: units.AddUpkeep(in.unit, in.amount); break;
		case Op::Request: step.Request({in.team, in.amount, in.unit, in.consumer, in.tag}); break;
		case Op::Gain: step.Gain(in.team, in.resource, in.resource == MASS ? in.amount.m : in.amount.e); break;
		case Op::Values: step.SetValues(in.values); break;
	}
}

void Put(Trace::Bytes& b, const Input& in) {
	b.Put(static_cast<uint8_t>(in.op));
	b.Put(in.unit);
	switch (in.op) {
		case Op::Builder:
		case Op::Rate: b.Put(in.rate); break;
		case Op::Finished:
			EachDefValue(in.def, [&](const auto& x) { b.Put(x); });
			b.Put(static_cast<uint8_t>((in.def.infinite ? INFINITE_PRODUCTION : 0) | (in.def.converter ? CONVERTER : 0)
				| (in.def.natural ? NATURAL_PRODUCTION : 0)));
			PutPair(b, in.def.productionCap);
			break;
		case Op::Destroyed: break;
		case Op::Extra:
		case Op::Upkeep: PutPair(b, in.amount); break;
		case Op::Adjacency:
			b.Put(in.factors.energy);
			b.Put(in.factors.mass);
			b.Put(in.factors.upkeep);
			b.Put(in.factors.buildEnergy);
			b.Put(in.factors.buildMass);
			break;
		case Op::ProductionOff:
		case Op::WorkSuspended: PutBool(b, in.on); break;
		case Op::Request:
			b.Put(in.team);
			PutPair(b, in.amount);
			b.Put(in.consumer);
			b.Put(in.tag);
			break;
		case Op::Gain:
			b.Put(in.team);
			PutPair(b, in.amount);
			b.Put(static_cast<uint8_t>(in.resource));
			break;
		case Op::Values: PutValues(b, in.values); break;
	}
}

bool Get(Trace::ByteReader& b, Input& in) {
	in = Input{};
	const uint8_t op = b.Get<uint8_t>();
	if (op > static_cast<uint8_t>(Op::Values)) return false;
	in.op = static_cast<Op>(op);
	in.unit = b.Get<UnitId>();
	switch (in.op) {
		case Op::Builder:
		case Op::Rate: in.rate = b.Get<float>(); break;
		case Op::Finished: {
			EachDefValue(in.def, [&](auto& x) { x = b.Get<std::remove_reference_t<decltype(x)>>(); });
			const uint8_t flags = b.Get<uint8_t>();
			in.def.infinite = (flags & INFINITE_PRODUCTION) != 0;
			in.def.converter = (flags & CONVERTER) != 0;
			in.def.natural = (flags & NATURAL_PRODUCTION) != 0;
			in.def.productionCap = GetPair(b);
			break;
		}
		case Op::Destroyed: break;
		case Op::Extra:
		case Op::Upkeep: in.amount = GetPair(b); break;
		case Op::Adjacency:
			in.factors.energy = b.Get<float>();
			in.factors.mass = b.Get<float>();
			in.factors.upkeep = b.Get<float>();
			in.factors.buildEnergy = b.Get<float>();
			in.factors.buildMass = b.Get<float>();
			break;
		case Op::ProductionOff:
		case Op::WorkSuspended: in.on = GetBool(b); break;
		case Op::Request:
			in.team = b.Get<int32_t>();
			in.amount = GetPair(b);
			in.consumer = b.Get<uint32_t>();
			in.tag = b.Get<uint32_t>();
			break;
		case Op::Gain:
			in.team = b.Get<int32_t>();
			in.amount = GetPair(b);
			in.resource = b.Get<uint8_t>() == 0 ? MASS : ENERGY;
			break;
		case Op::Values: GetValues(b, in.values); break;
	}
	return !b.Failed() && b.Left() == 0;
}

void PutInit(Trace::Bytes& b, int32_t maxUnits, int32_t teams, const StepValues& values) {
	b.Put(maxUnits);
	b.Put(teams);
	PutValues(b, values);
}

bool GetInit(Trace::ByteReader& b, int32_t& maxUnits, int32_t& teams, StepValues& values) {
	maxUnits = b.Get<int32_t>();
	teams = b.Get<int32_t>();
	GetValues(b, values);
	return !b.Failed() && b.Left() == 0 && maxUnits > 0 && maxUnits <= MAX_TRACE_UNITS && teams > 0 && teams <= MAX_TRACE_TEAMS;
}

void Snapshot::Init(int32_t maxUnits, int32_t teamCount) {
	units.assign(static_cast<size_t>(std::max<int32_t>(0, maxUnits)), {});
	listed.clear();
	listed.reserve(units.size() * UNIT_LISTS);
	teams.assign(static_cast<size_t>(std::max<int32_t>(0, teamCount)), {});
	for (Side& side : teams) side.takes.assign(teams.size(), 0);
}

void Snapshot::Take(const EconomyStep& step, const World& world) {
	for (const UnitId id : listed) units[static_cast<size_t>(id)] = Unit{};
	listed.clear();
	const auto add = [&](UnitId id) {
		units[static_cast<size_t>(id)] = {world.Team(id), world.Active(id)};
		listed.push_back(id);
	};
	for (const UnitId id : step.Units().Producers()) add(id);
	for (const UnitId id : step.Units().Upkeeps()) add(id);
	const int32_t n = static_cast<int32_t>(teams.size());
	for (int32_t team = 0; team < n; ++team) {
		Side& side = teams[static_cast<size_t>(team)];
		side.stored = world.Stored(team);
		side.storage = world.Storage(team);
		side.free = world.Free(team);
		side.passes = world.Passes(team);
		for (int32_t to = 0; to < n; ++to) side.takes[static_cast<size_t>(to)] = world.Takes(team, to) ? 1 : 0;
	}
}

const Snapshot::Side* Snapshot::SideOf(int32_t team) const {
	return (team >= 0 && static_cast<size_t>(team) < teams.size()) ? &teams[static_cast<size_t>(team)] : nullptr;
}

bool Snapshot::Active(UnitId unit) const {
	return unit < 0 || static_cast<size_t>(unit) >= units.size() || units[static_cast<size_t>(unit)].active;
}

int32_t Snapshot::Team(UnitId unit) const {
	return (unit >= 0 && static_cast<size_t>(unit) < units.size()) ? units[static_cast<size_t>(unit)].team : -1;
}

bool Snapshot::Free(int32_t team) const { return SideOf(team) != nullptr && SideOf(team)->free; }
Amounts Snapshot::Stored(int32_t team) const { return SideOf(team) != nullptr ? SideOf(team)->stored : Amounts{}; }
Amounts Snapshot::Storage(int32_t team) const { return SideOf(team) != nullptr ? SideOf(team)->storage : Amounts{}; }
bool Snapshot::Passes(int32_t team) const { return SideOf(team) != nullptr && SideOf(team)->passes; }

bool Snapshot::Takes(int32_t from, int32_t to) const {
	const Side* side = SideOf(from);
	return side != nullptr && SideOf(to) != nullptr && side->takes[static_cast<size_t>(to)] != 0;
}

void Snapshot::Put(Trace::Bytes& b) const {
	b.Put(static_cast<uint32_t>(listed.size()));
	for (const UnitId id : listed) {
		b.Put(id);
		b.Put(units[static_cast<size_t>(id)].team);
		PutBool(b, units[static_cast<size_t>(id)].active);
	}
	for (const Side& side : teams) {
		PutPair(b, side.stored);
		PutPair(b, side.storage);
		PutBool(b, side.free);
		PutBool(b, side.passes);
		for (const uint8_t takes : side.takes) b.Put(takes);
	}
}

bool Snapshot::Get(Trace::ByteReader& b) {
	for (const UnitId id : listed) units[static_cast<size_t>(id)] = Unit{};
	listed.clear();
	const uint32_t count = b.Get<uint32_t>();
	if (count > units.size() * UNIT_LISTS) return false;
	for (uint32_t i = 0; i < count; ++i) {
		const UnitId id = b.Get<UnitId>();
		if (id < 0 || static_cast<size_t>(id) >= units.size()) return false;
		Unit& u = units[static_cast<size_t>(id)];
		u.team = b.Get<int32_t>();
		u.active = GetBool(b);
		listed.push_back(id);
	}
	for (Side& side : teams) {
		side.stored = GetPair(b);
		side.storage = GetPair(b);
		side.free = GetBool(b);
		side.passes = GetBool(b);
		for (uint8_t& takes : side.takes) takes = b.Get<uint8_t>();
	}
	return !b.Failed();
}

void Settle(EconomyStep& step, Step now, const World& world) {
	step.Open(now, world);
	Grant grant;
	while (step.Next(grant)) step.Done(true);
	step.Close(now, world);
}

} // namespace KT1::Core::Economy
