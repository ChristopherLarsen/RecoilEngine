/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the replaying World (Replay.h). A row the walk does not expect next ends the replay: Failed().

#include <algorithm>

#include "Replay.h"

#include "ReplayFields.h"

namespace KT1::Core::BuildSteps {

namespace {

constexpr int32_t MOST_UNITS = 1 << 20;     // DESIGN: a larger size is a damaged row
constexpr int32_t MOST_TEAMS = 1 << 10;     // DESIGN

} // namespace

bool Replayer::NextRead(Read which) const {
	return !rows.empty() && rows.front().size() >= 2 && static_cast<Row>(rows.front()[0]) == Row::Read
		&& static_cast<Read>(rows.front()[1]) == which;
}

bool Replayer::Pop(Bytes& row) {
	if (rows.empty()) return false;
	row = std::move(rows.front());
	rows.pop_front();
	return true;
}

void Replayer::Run() {
	Bytes row;
	while (!failed && Pop(row)) Dispatch(row);
}

void Replayer::Init(Trace::ByteReader& in) {
	Fields::Get get{in};
	int32_t maxUnits = 0;
	int32_t teams = 0;
	Values values;
	std::vector<DefFacts> defs;
	CommandIds commands;
	get(maxUnits);
	get(teams);
	values.Visit(get);
	get.List(defs);
	get(commands.capture);
	if (in.Failed() || maxUnits < 0 || maxUnits > MOST_UNITS || teams < 0 || teams > MOST_TEAMS) {
		failed = true;
		return;
	}
	walk.Init(maxUnits, teams, values, std::move(defs), commands);
	ready = true;
}

void Replayer::Dispatch(const Bytes& row) {
	Trace::ByteReader in{std::span<const uint8_t>(row)};
	const Row kind = static_cast<Row>(in.Get<uint8_t>());
	if (kind == Row::Init) {
		Init(in);
	} else if (!ready) {
		failed = true;
	} else if (kind == Row::Input) {
		Input change;
		if (GetInput(in, change)) walk.Apply(change);
		else failed = true;
	} else if (kind == Row::Step) {
		Pending pending;
		walk.Step(in.Get<int32_t>(), *this, pending);
	} else if (kind == Row::Grant) {
		const uint32_t tag = in.Get<uint32_t>();
		const float share = in.Get<float>();
		walk.Grant(tag, share, in.Get<int32_t>(), *this);
	} else if (kind == Row::AllowCommand) {
		CommandAsk ask;
		Fields::Get get{in};
		Fields::Command(get, ask);
		walk.AllowCommand(ask, *this);
	} else if (kind == Row::AllowCreation) {
		CreationAsk ask;
		Fields::Get get{in};
		Fields::Creation(get, ask);
		walk.AllowCreation(ask, *this);
	} else {
		failed = true;       // an answer nobody asked for
	}
}

template<class T> T Replayer::Answered(Read which, int32_t argument) {
	T answer{};
	Bytes row;
	if (failed || !Pop(row)) {
		failed = true;
		return answer;
	}
	Trace::ByteReader in{std::span<const uint8_t>(row)};
	const bool read = static_cast<Row>(in.Get<uint8_t>()) == Row::Read;
	const bool same = static_cast<Read>(in.Get<uint8_t>()) == which && in.Get<int32_t>() == argument;
	Fields::Get get{in};
	if constexpr (requires { get(answer); }) get(answer);
	else Fields::Each(get, answer);
	if (!read || !same || in.Failed()) {
		failed = true;
		return T{};
	}
	return answer;
}

Trace::ByteReader Replayer::Returned() {
	Bytes row;
	while (!failed && Pop(row)) {
		if (!row.empty() && static_cast<Row>(row.front()) == Row::Return) {
			last = std::move(row);
			return Trace::ByteReader{std::span<const uint8_t>(last).subspan(1)};
		}
		Dispatch(row);       // a change the write raised
	}
	failed = true;
	return {};
}

UnitFacts Replayer::Unit(UnitId unit) { return Answered<UnitFacts>(Read::Unit, unit); }
CaptureCargo Replayer::CargoOf(UnitId unit) { return Answered<CaptureCargo>(Read::CargoOf, unit); }
bool Replayer::Allied(int32_t team, int32_t) {
	// Before the settle rechecked ownership, the pause read followed the builder directly.
	if (NextRead(Read::Paused)) return true;
	return Answered<bool>(Read::Allied, team);
}
bool Replayer::MayCreate(int32_t def, int32_t) { return Answered<bool>(Read::MayCreate, def); }
Place Replayer::Where(UnitId unit) { return Answered<Place>(Read::Where, unit); }
UnitId Replayer::Building(UnitId unit) { return Answered<UnitId>(Read::Building, unit); }
bool Replayer::Paused(UnitId unit) {
	// Older unit reclaim traces started with the order itself.
	if (NextRead(Read::Order)) return false;
	return Answered<bool>(Read::Paused, unit);
}
bool Replayer::Queued(UnitId factory) { return Answered<bool>(Read::Queued, factory); }
bool Replayer::HasOrders(UnitId unit) { return Answered<bool>(Read::HasOrders, unit); }
Guards Replayer::GuardsOf(UnitId unit) { return Answered<Guards>(Read::GuardsOf, unit); }
CommandFacts Replayer::Order(UnitId unit) { return Answered<CommandFacts>(Read::Order, unit); }
FeatureFacts Replayer::Feature(int32_t feature) { return Answered<FeatureFacts>(Read::Feature, feature); }
Amounts Replayer::BuildFactors(UnitId unit) {
	// Earlier traces recorded the undiscounted request and ledger, without a factors read.
	if (NextRead(Read::BuildFactors)) return Answered<Amounts>(Read::BuildFactors, unit);
	return {1, 1};
}

Amounts Replayer::Stored(int32_t team) { return Answered<Amounts>(Read::Stored, team); }
Amounts Replayer::Storage(int32_t team) { return Answered<Amounts>(Read::Storage, team); }
float Replayer::TeamValue(int32_t team, Param) { return Answered<float>(Read::TeamValue, team); }

void Replayer::Near(const Core::Placement::Rect&, std::vector<NearUnit>& out) {
	Bytes row;
	if (failed || !Pop(row)) {
		failed = true;
		return;
	}
	Trace::ByteReader in{std::span<const uint8_t>(row)};
	const bool read = static_cast<Row>(in.Get<uint8_t>()) == Row::Read;
	const bool same = static_cast<Read>(in.Get<uint8_t>()) == Read::Near;
	in.Get<int32_t>();
	Fields::Get get{in};
	get.List(out);
	if (!read || !same || in.Failed()) failed = true;
}

template<class... A> Trace::ByteReader Replayer::Written(Write which, A... args) {
	Trace::ByteReader in = Returned();
	if (failed) return in;
	Trace::Bytes asked;
	Fields::Arguments(asked, which, args...);
	const std::span<const uint8_t> want = asked.View();
	const std::span<const uint8_t> got = in.Take(want.size());
	failed = !std::equal(want.begin(), want.end(), got.begin(), got.end());
	return in;
}

ShieldWork Replayer::ShieldOf(UnitId unit) {
	return NextRead(Read::ShieldOf) ? Answered<ShieldWork>(Read::ShieldOf, unit) : ShieldWork{};
}
void Replayer::RepairShield(UnitId unit, float amount) { Written(Write::RepairShield, unit, amount); }
FuelWork Replayer::FuelOf(UnitId unit) {
	return NextRead(Read::FuelOf) ? Answered<FuelWork>(Read::FuelOf, unit) : FuelWork{};
}
bool Replayer::HelpsUpgrade(UnitId builder, UnitId) {   // earlier traces hold no such read
	return NextRead(Read::HelpsUpgrade) && Answered<bool>(Read::HelpsUpgrade, builder);
}
void Replayer::Refuel(UnitId unit, float seconds) { Written(Write::Refuel, unit, seconds); }

void Replayer::SetHealth(UnitId unit, float health) { Written(Write::Health, unit, health); }

void Replayer::SetBuild(UnitId unit, float health, float progress) { Written(Write::Build, unit, health, progress); }

void Replayer::SetMaxHealth(UnitId unit, float health) { Written(Write::MaxHealth, unit, health); }

void Replayer::SetCapture(UnitId unit, float progress) { Written(Write::Capture, unit, progress); }

void Replayer::Destroy(UnitId unit) { Written(Write::Destroy, unit); }

UnitId Replayer::Create(int32_t def, const Place& place, int32_t facing, int32_t team) {
	Trace::ByteReader in = Written(Write::Create, def, place, facing, team);
	const UnitId made = in.Get<int32_t>();
	return failed ? NONE : made;
}

void Replayer::DestroyFeature(int32_t feature) { Written(Write::DestroyFeature, feature); }

void Replayer::SetFeature(int32_t feature, Amounts left, float progress, Amounts maxima) {
	Written(Write::SetFeature, feature, left, progress, maxima);
}

void Replayer::Request(int32_t team, Amounts amount, UnitId unit, uint32_t tag) {
	Written(Write::Request, team, amount, unit, tag);
}

void Replayer::Gain(int32_t team, Amounts amount) { Written(Write::Gain, team, amount); }

void Replayer::ReclaimOrder(UnitId builder, int32_t feature) { Written(Write::ReclaimOrder, builder, feature); }

void Replayer::UnitValue(UnitId unit, Param param, float value) {
	Written(Write::UnitValue, unit, static_cast<int32_t>(param), value);
}

void Replayer::SetTeamValue(int32_t team, Param param, float value, bool allied) {
	Written(Write::TeamValue, team, static_cast<int32_t>(param), value, allied);
}

} // namespace KT1::Core::BuildSteps
