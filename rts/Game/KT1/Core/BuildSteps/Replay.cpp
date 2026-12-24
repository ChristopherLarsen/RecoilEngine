/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the trace rows and the recording World (Replay.h).

#include "Replay.h"

#include "ReplayFields.h"

namespace KT1::Core::BuildSteps {

namespace {

void Kind(Trace::Bytes& bytes, Row kind) { bytes.Put(static_cast<uint8_t>(kind)); }

} // namespace

void PutInit(Trace::Bytes& bytes, int32_t maxUnits, int32_t teams, const Values& values, std::span<const DefFacts> defs,
		CommandIds commands) {
	Kind(bytes, Row::Init);
	Fields::Put put{bytes};
	put(maxUnits);
	put(teams);
	Values v = values;
	v.Visit(put);
	std::vector<DefFacts> list(defs.begin(), defs.end());
	put.List(list);
	put(commands.capture);
}

void PutInput(Trace::Bytes& bytes, const Input& in) {
	Kind(bytes, Row::Input);
	bytes.Put(static_cast<uint8_t>(in.op));
	Input copy = in;
	Fields::Put put{bytes};
	Fields::Input(put, copy);
}

bool GetInput(Trace::ByteReader& bytes, Input& in) {
	in = {};
	const uint8_t op = bytes.Get<uint8_t>();
	if (op > static_cast<uint8_t>(Op::StationWork)) return false;
	in.op = static_cast<Op>(op);
	Fields::Get get{bytes};
	Fields::Input(get, in);
	return !bytes.Failed();
}

void PutStep(Trace::Bytes& bytes, int32_t now) {
	Kind(bytes, Row::Step);
	bytes.Put(now);
}

void PutGrant(Trace::Bytes& bytes, uint32_t tag, float share, int32_t now) {
	Kind(bytes, Row::Grant);
	bytes.Put(tag);
	bytes.Put(share);
	bytes.Put(now);
}

void PutCommand(Trace::Bytes& bytes, const CommandAsk& ask) {
	Kind(bytes, Row::AllowCommand);
	CommandAsk copy = ask;
	Fields::Put put{bytes};
	Fields::Command(put, copy);
}

void PutCreation(Trace::Bytes& bytes, const CreationAsk& ask) {
	Kind(bytes, Row::AllowCreation);
	CreationAsk copy = ask;
	Fields::Put put{bytes};
	Fields::Creation(put, copy);
}

void Recorder::Send() {
	sink(bytes.View());
	bytes.Clear();
}

// the row is built after the inner call, which may have recorded rows of its own
template<class T> T Recorder::Answer(Read which, int32_t argument, T answer) {
	Kind(bytes, Row::Read);
	bytes.Put(static_cast<uint8_t>(which));
	bytes.Put(argument);
	Fields::Put put{bytes};
	T copy = answer;
	if constexpr (requires { put(copy); }) put(copy);
	else Fields::Each(put, copy);
	Send();
	return answer;
}

UnitFacts Recorder::Unit(UnitId unit) { return Answer(Read::Unit, unit, inner.Unit(unit)); }
CaptureCargo Recorder::CargoOf(UnitId unit) { return Answer(Read::CargoOf, unit, inner.CargoOf(unit)); }
bool Recorder::Allied(int32_t team, int32_t other) { return Answer(Read::Allied, team, inner.Allied(team, other)); }
bool Recorder::MayCreate(int32_t def, int32_t team) { return Answer(Read::MayCreate, def, inner.MayCreate(def, team)); }
Place Recorder::Where(UnitId unit) { return Answer(Read::Where, unit, inner.Where(unit)); }
UnitId Recorder::Building(UnitId unit) { return Answer(Read::Building, unit, inner.Building(unit)); }
bool Recorder::Paused(UnitId unit) { return Answer(Read::Paused, unit, inner.Paused(unit)); }
bool Recorder::Queued(UnitId factory) { return Answer(Read::Queued, factory, inner.Queued(factory)); }
bool Recorder::HasOrders(UnitId unit) { return Answer(Read::HasOrders, unit, inner.HasOrders(unit)); }
Guards Recorder::GuardsOf(UnitId unit) { return Answer(Read::GuardsOf, unit, inner.GuardsOf(unit)); }
CommandFacts Recorder::Order(UnitId unit) { return Answer(Read::Order, unit, inner.Order(unit)); }
FeatureFacts Recorder::Feature(int32_t feature) { return Answer(Read::Feature, feature, inner.Feature(feature)); }
Amounts Recorder::BuildFactors(UnitId unit) { return Answer(Read::BuildFactors, unit, inner.BuildFactors(unit)); }
Amounts Recorder::Stored(int32_t team) { return Answer(Read::Stored, team, inner.Stored(team)); }
Amounts Recorder::Storage(int32_t team) { return Answer(Read::Storage, team, inner.Storage(team)); }

float Recorder::TeamValue(int32_t team, Param param) {
	return Answer(Read::TeamValue, team, inner.TeamValue(team, param));
}

void Recorder::Near(const Core::Placement::Rect& rect, std::vector<NearUnit>& out) {
	inner.Near(rect, out);
	Kind(bytes, Row::Read);
	bytes.Put(static_cast<uint8_t>(Read::Near));
	bytes.Put(int32_t(0));
	Fields::Put put{bytes};
	put.List(out);
	Send();
}

template<class... A> void Recorder::Returned(Write which, A... args) {
	Kind(bytes, Row::Return);
	Fields::Arguments(bytes, which, args...);
	Send();
}

ShieldWork Recorder::ShieldOf(UnitId unit) { return Answer(Read::ShieldOf, unit, inner.ShieldOf(unit)); }
void Recorder::RepairShield(UnitId unit, float amount) {
	inner.RepairShield(unit, amount);
	Returned(Write::RepairShield, unit, amount);
}
FuelWork Recorder::FuelOf(UnitId unit) { return Answer(Read::FuelOf, unit, inner.FuelOf(unit)); }
bool Recorder::HelpsUpgrade(UnitId builder, UnitId target) {
	return Answer(Read::HelpsUpgrade, builder, inner.HelpsUpgrade(builder, target));
}
void Recorder::Refuel(UnitId unit, float seconds) {
	inner.Refuel(unit, seconds);
	Returned(Write::Refuel, unit, seconds);
}

void Recorder::SetHealth(UnitId unit, float health) {
	inner.SetHealth(unit, health);
	Returned(Write::Health, unit, health);
}

void Recorder::SetBuild(UnitId unit, float health, float progress) {
	inner.SetBuild(unit, health, progress);
	Returned(Write::Build, unit, health, progress);
}

void Recorder::SetMaxHealth(UnitId unit, float health) {
	inner.SetMaxHealth(unit, health);
	Returned(Write::MaxHealth, unit, health);
}

void Recorder::SetCapture(UnitId unit, float progress) {
	inner.SetCapture(unit, progress);
	Returned(Write::Capture, unit, progress);
}

void Recorder::Destroy(UnitId unit) {
	inner.Destroy(unit);
	Returned(Write::Destroy, unit);
}

void Recorder::DestroyReclaimed(UnitId unit) {
	inner.DestroyReclaimed(unit);
	Returned(Write::Destroy, unit);   // one write in the record: a replay checks that the unit went
}

UnitId Recorder::Create(int32_t def, const Place& place, int32_t facing, int32_t team) {
	const Place at = place;      // the call may change what `place` refers to
	const UnitId made = inner.Create(def, place, facing, team);
	Kind(bytes, Row::Return);
	Fields::Arguments(bytes, Write::Create, def, at, facing, team);
	bytes.Put(made);
	Send();
	return made;
}

void Recorder::DestroyFeature(int32_t feature) {
	inner.DestroyFeature(feature);
	Returned(Write::DestroyFeature, feature);
}

void Recorder::SetFeature(int32_t feature, Amounts left, float progress, Amounts maxima) {
	inner.SetFeature(feature, left, progress, maxima);
	Returned(Write::SetFeature, feature, left, progress, maxima);
}

void Recorder::Request(int32_t team, Amounts amount, UnitId unit, uint32_t tag) {
	inner.Request(team, amount, unit, tag);
	Returned(Write::Request, team, amount, unit, tag);
}

void Recorder::Gain(int32_t team, Amounts amount) {
	inner.Gain(team, amount);
	Returned(Write::Gain, team, amount);
}

void Recorder::ReclaimOrder(UnitId builder, int32_t feature) {
	inner.ReclaimOrder(builder, feature);
	Returned(Write::ReclaimOrder, builder, feature);
}

void Recorder::UnitValue(UnitId unit, Param param, float value) {
	inner.UnitValue(unit, param, value);
	Returned(Write::UnitValue, unit, static_cast<int32_t>(param), value);
}

void Recorder::SetTeamValue(int32_t team, Param param, float value, bool allied) {
	inner.SetTeamValue(team, param, value, allied);
	Returned(Write::TeamValue, team, static_cast<int32_t>(param), value, allied);
}

} // namespace KT1::Core::BuildSteps
