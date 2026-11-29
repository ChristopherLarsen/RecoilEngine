/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the replaying World (Replay.h). A row the walk does not expect next ends the replay: Failed().

#include "Replay.h"

#include "ReplayFields.h"

namespace KT1::Core::BuildSteps {

namespace {

constexpr int32_t MOST_UNITS = 1 << 20;     // DESIGN: a larger size is a damaged row
constexpr int32_t MOST_TEAMS = 1 << 10;     // DESIGN

} // namespace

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
Place Replayer::Where(UnitId unit) { return Answered<Place>(Read::Where, unit); }
UnitId Replayer::Building(UnitId unit) { return Answered<UnitId>(Read::Building, unit); }
bool Replayer::Paused(UnitId unit) { return Answered<bool>(Read::Paused, unit); }
bool Replayer::Queued(UnitId factory) { return Answered<bool>(Read::Queued, factory); }
bool Replayer::HasOrders(UnitId unit) { return Answered<bool>(Read::HasOrders, unit); }
Guards Replayer::GuardsOf(UnitId unit) { return Answered<Guards>(Read::GuardsOf, unit); }
CommandFacts Replayer::Order(UnitId unit) { return Answered<CommandFacts>(Read::Order, unit); }
FeatureFacts Replayer::Feature(int32_t feature) { return Answered<FeatureFacts>(Read::Feature, feature); }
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

UnitId Replayer::Create(int32_t, const Place&, int32_t, int32_t) {
	Trace::ByteReader in = Returned();
	const UnitId made = in.Get<int32_t>();
	return failed ? NONE : made;
}

} // namespace KT1::Core::BuildSteps
