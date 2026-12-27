/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the recorded form of a tracking pass behind TrackRecord.h (LUA-FREE S10, H02). No engine include.

#include "TrackRecord.h"

#include <algorithm>

#include "OrdersConfig.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Orders {

namespace {

struct GatherValues {
	std::vector<float>& out;
	template<class T> void Field(const char*, T& v) { out.push_back(static_cast<float>(v)); }
};

struct ApplyValues {
	const std::vector<float>& in;
	size_t at = 0;
	template<class T> void Field(const char*, T& v) {
		if (at < in.size())
			v = static_cast<T>(in[at]);
		++at;
	}
};

template<class S> void TrackMembers(OrdersConfig& config, S& s) {
	config.track.Describe(s);
	config.refill.Describe(s);
	config.boxed.Describe(s);
}

} // namespace

std::vector<float> TrackValues(const OrdersConfig& config) {
	OrdersConfig copy = config;
	std::vector<float> out;
	GatherValues gather{out};
	TrackMembers(copy, gather);
	return out;
}

OrdersConfig TrackConfigOf(const OrdersConfig& base, const TrackInit& init) {
	OrdersConfig config = base;
	ApplyValues apply{init.values};
	TrackMembers(config, apply);
	config.arrival_radius_mu = init.arrivalRadiusMu;
	config.track.give_up_s = init.giveUpS;
	config.refill.schedule = init.schedule;
	config.track.skip_far_order_fill = init.skipFarOrderFill;
	config.track.skip_far_refill = init.skipFarRefill;
	if (!init.fillBudget)
		config.track.fill_budget_squares = 0;
	return config;
}

void MakeTrackRun(const TrackInit& init, TrackRun& run) {
	Rate::SetStepsPerSecond(init.stepsPerSecond);
	const Trig trig = run.params.trig;
	run.params = MakeTrackParams(TrackConfigOf(OrdersConfig{}, init));
	run.params.trig = trig;
	run.settings = init.settings;
	run.ids = init.ids;
}

void ApplyTrackInit(const TrackInit& init, State& state, TrackRun& run) {
	MakeTrackRun(init, run);
	const int32_t defCount = std::max<int32_t>(0, static_cast<int32_t>(init.defFlags.size()) - 1);
	state.Init(init.maxUnits, defCount, init.settings.mapX, init.settings.mapZ,
	           TrackConfigOf(OrdersConfig{}, init));
	for (size_t i = 0; i < init.defFlags.size() && i < state.defs.size(); ++i)
		state.defs[i].flags = init.defFlags[i];
}

void ApplyTrackEvent(State& state, const TrackEvent& event) {
	switch (event.kind) {
		case TrackEventKind::Leave: state.Forget(event.unit); break;
		case TrackEventKind::Fresh: NoteFresh(state, event.unit, event.defId, event.step); break;
		case TrackEventKind::Mark: state.changes.Mark(event.x, event.z, event.radius, event.step); break;
		case TrackEventKind::Stopped: NoteStopped(state, event.unit); break;
		case TrackEventKind::Count: break;
	}
}

float BlockRadius(const DefFacts& def) { return std::max(def.halfX, def.halfZ); }

// ---- serving a walk from a record ----------------------------------------------------------------------------------

ReplayTrackPort::ReplayTrackPort(const TrackInput& in) {
	byUnit.reserve(in.units.size());
	for (const TrackUnit& u: in.units)
		byUnit.push_back(&u);
	std::stable_sort(byUnit.begin(), byUnit.end(), [](const TrackUnit* a, const TrackUnit* b) {
		return a->facts.unit < b->facts.unit;
	});
}

const TrackUnit* ReplayTrackPort::Find(UnitId unit) const {
	const auto it = std::lower_bound(byUnit.begin(), byUnit.end(), unit,
		[](const TrackUnit* u, UnitId id) { return u->facts.unit < id; });
	return (it != byUnit.end() && (*it)->facts.unit == unit) ? *it : nullptr;
}

const TrackUnit* ReplayTrackPort::Answer(UnitId unit, uint16_t asked) {
	const TrackUnit* u = Find(unit);
	if (u != nullptr && (u->asked & asked) != 0)
		return u;
	unanswered.emplace_back(unit, asked);
	return nullptr;
}

bool ReplayTrackPort::Read(UnitId unit, TrackFacts& facts) {
	const TrackUnit* u = Find(unit);
	if (u != nullptr)
		facts = u->facts;
	return u != nullptr;
}

bool ReplayTrackPort::InFactory(const TrackFacts& facts) {
	const TrackUnit* u = Answer(facts.unit, ASKED_FACTORY);
	return u != nullptr && u->inFactory;
}

bool ReplayTrackPort::BoxedIn(const TrackFacts& facts) {
	const TrackUnit* u = Answer(facts.unit, ASKED_BOXED);
	return u != nullptr && u->boxed;
}

bool ReplayTrackPort::InsideStructure(const TrackFacts& facts) {
	const TrackUnit* u = Answer(facts.unit, ASKED_INSIDE);
	return u != nullptr && u->inside;
}

std::span<const AheadUnit> ReplayTrackPort::Ahead(UnitId unit, float, float, float) {
	const TrackUnit* u = Answer(unit, ASKED_AHEAD);
	return (u != nullptr) ? std::span<const AheadUnit>(u->ahead) : std::span<const AheadUnit>();
}

FillAnswer ReplayTrackPort::Fill(UnitId unit, float, float, FillKind) {
	const TrackUnit* u = Answer(unit, ASKED_FILL);
	return (u != nullptr) ? u->fill : FillAnswer{};
}

bool ReplayTrackPort::FillKnown(UnitId unit, float, float, FillAnswer& answer) {
	const TrackUnit* u = Answer(unit, ASKED_KNOWN);
	if (u == nullptr || !u->known)
		return false;
	answer = u->fill;
	return true;
}

FillAnswer ReplayTrackPort::Probe(UnitId unit, int32_t k, float& x, float& z) {
	if (const TrackUnit* u = Find(unit)) {
		for (const TrackProbe& probe: u->probes) {
			if (probe.k != k)
				continue;
			x = probe.x;
			z = probe.z;
			return probe.answer;
		}
	}
	unanswered.emplace_back(unit, ASKED_FILL);
	return {};
}

uint8_t ReplayTrackPort::Shape(UnitId unit) {
	const TrackUnit* u = Answer(unit, ASKED_SHAPE);
	return (u != nullptr) ? u->shape : uint8_t{0};
}

RouteFacts ReplayTrackPort::Route(UnitId unit) {
	const TrackUnit* u = Answer(unit, ASKED_ROUTE);
	return (u != nullptr) ? u->route : RouteFacts{};
}

float ReplayTrackPort::GroundHeight(UnitId unit, float, float) {
	const TrackUnit* u = Answer(unit, ASKED_HEIGHT);
	return (u != nullptr) ? u->groundY : 0;
}

bool ReplayTrackPort::FrontTag(UnitId unit, uint32_t& tag) {
	const TrackUnit* u = Answer(unit, ASKED_FRONT);
	if (u == nullptr || !u->hasFrontTag)
		return false;
	tag = u->frontTag;
	return true;
}

// ---- recording a live walk -----------------------------------------------------------------------------------------

TrackUnit& RecordingTrackPort::Of(UnitId unit) {
	if (record.units.empty() || record.units.back().facts.unit != unit) {
		record.units.emplace_back();
		record.units.back().facts.unit = unit;
	}
	return record.units.back();
}

bool RecordingTrackPort::Read(UnitId unit, TrackFacts& facts) {
	if (!live.Read(unit, facts))
		return false;
	Of(unit).facts = facts;
	return true;
}

bool RecordingTrackPort::InFactory(const TrackFacts& facts) {
	TrackUnit& u = Of(facts.unit);
	u.asked |= ASKED_FACTORY;
	return u.inFactory = live.InFactory(facts);
}

bool RecordingTrackPort::BoxedIn(const TrackFacts& facts) {
	TrackUnit& u = Of(facts.unit);
	u.asked |= ASKED_BOXED;
	return u.boxed = live.BoxedIn(facts);
}

bool RecordingTrackPort::InsideStructure(const TrackFacts& facts) {
	TrackUnit& u = Of(facts.unit);
	u.asked |= ASKED_INSIDE;
	return u.inside = live.InsideStructure(facts);
}

std::span<const AheadUnit> RecordingTrackPort::Ahead(UnitId unit, float x, float z, float radius) {
	const std::span<const AheadUnit> found = live.Ahead(unit, x, z, radius);
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_AHEAD;
	u.ahead.assign(found.begin(), found.end());
	return u.ahead;
}

FillAnswer RecordingTrackPort::Fill(UnitId unit, float gx, float gz, FillKind kind) {
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_FILL;
	return u.fill = live.Fill(unit, gx, gz, kind);
}

bool RecordingTrackPort::FillKnown(UnitId unit, float gx, float gz, FillAnswer& answer) {
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_KNOWN;
	u.known = live.FillKnown(unit, gx, gz, answer);
	if (u.known) {
		u.asked |= ASKED_FILL;
		u.fill = answer;
	}
	return u.known;
}

FillAnswer RecordingTrackPort::Probe(UnitId unit, int32_t k, float& x, float& z) {
	const FillAnswer answer = live.Probe(unit, k, x, z);
	Of(unit).probes.push_back({k, x, z, answer});
	return answer;
}

uint8_t RecordingTrackPort::Shape(UnitId unit) {
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_SHAPE;
	return u.shape = live.Shape(unit);
}

RouteFacts RecordingTrackPort::Route(UnitId unit) {
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_ROUTE;
	return u.route = live.Route(unit);
}

float RecordingTrackPort::GroundHeight(UnitId unit, float x, float z) {
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_HEIGHT;
	return u.groundY = live.GroundHeight(unit, x, z);
}

bool RecordingTrackPort::FrontTag(UnitId unit, uint32_t& tag) {
	const bool found = live.FrontTag(unit, tag);
	TrackUnit& u = Of(unit);
	u.asked |= ASKED_FRONT;
	u.hasFrontTag = found;
	u.frontTag = found ? tag : 0;
	return found;
}

void RunTrackStep(State& state, TrackRun& run, const TrackInput& in, TrackOutput& out,
                  std::vector<std::pair<UnitId, uint16_t>>* unanswered) {
	if (in.hasInit)
		ApplyTrackInit(in.init, state, run);
	for (const TrackEvent& event: in.events)
		ApplyTrackEvent(state, event);
	ReplayTrackPort port(in);
	WalkTracking(state, run.params, run.settings, in.now, in.movers, port, out);
	if (unanswered != nullptr)
		*unanswered = port.Unanswered();
}

} // namespace KT1::Core::Orders
