/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the serializers and columns behind TrackTrace.h. Every field is written by itself (no padding), in the
// order of the structs in TrackStep.h and TrackRecord.h; a bool is one byte. One Field list per struct serves both
// directions. No engine include.

#include "TrackTrace.h"

#include <type_traits>
#include <vector>

#include "Game/KT1/Core/Trace/TraceColumns.h"

namespace KT1::Core::Orders {

namespace {

struct Writing {
	Trace::Bytes& bytes;
	static constexpr bool READS = false;

	template<class T> void operator()(const T& v) { bytes.Put(v); }
	void Bool(const bool& v) { bytes.Put(static_cast<uint8_t>(v ? 1 : 0)); }
	template<class E> void Kind(const E& v, uint8_t) { bytes.Put(static_cast<uint8_t>(v)); }
	template<class T, class Each> void List(const std::vector<T>& list, Each each) {
		bytes.Put(static_cast<uint32_t>(list.size()));
		for (const T& entry: list)
			each(*this, entry);
	}
};

struct Reading {
	Trace::ByteReader& bytes;
	bool ok = true;
	static constexpr bool READS = true;

	template<class T> void operator()(T& v) { v = bytes.Get<T>(); }
	// a byte that is neither 0 nor 1 is damage
	void Bool(bool& v) {
		const uint8_t raw = bytes.Get<uint8_t>();
		ok = ok && raw <= 1;
		v = raw == 1;
	}
	// `end`: the first value that is no kind
	template<class E> void Kind(E& v, uint8_t end) {
		const uint8_t raw = bytes.Get<uint8_t>();
		ok = ok && raw < end;
		v = (raw < end) ? static_cast<E>(raw) : E{};
	}
	// a count over the bytes left is damage (each entry takes at least one)
	template<class T, class Each> void List(std::vector<T>& list, Each each) {
		const size_t n = bytes.Get<uint32_t>();
		ok = ok && n <= bytes.Left();
		list.assign(ok ? n : 0, T{});
		for (T& entry: list)
			each(*this, entry);
	}
};

// the struct as this direction takes it: const when writing
template<class S, class T> using Ref = std::conditional_t<S::READS, T&, const T&>;

template<class S> void InitFields(S& s, Ref<S, TrackInit> v) {
	s(v.stepsPerSecond);
	s(v.maxUnits);
	s(v.arrivalRadiusMu);
	s(v.giveUpS);
	s.Bool(v.schedule);
	s.Bool(v.skipFarOrderFill);
	s.Bool(v.skipFarRefill);
	s.Bool(v.fillBudget);
	s(v.settings.mapX);
	s(v.settings.mapZ);
	s.Bool(v.settings.terrainDeforms);
	s.Bool(v.settings.routeFollow);
	s(v.ids.insert);
	s(v.ids.remove);
	s(v.ids.move);
	s(v.ids.alt);
	s.List(v.defFlags, [](S& at, auto& flags) { at(flags); });
	s.List(v.values, [](S& at, auto& value) { at(value); });
}

template<class S> void EventFields(S& s, Ref<S, TrackEvent> v) {
	s.Kind(v.kind, static_cast<uint8_t>(TrackEventKind::Count));
	s(v.unit);
	s(v.defId);
	s(v.x);
	s(v.z);
	s(v.radius);
	s(v.step);
}

template<class S> void FactsFields(S& s, Ref<S, TrackFacts> v) {
	s(v.unit);
	s(v.defId);
	s.Bool(v.carried);
	s.Bool(v.stunned);
	s.Bool(v.hasCommand);
	s.Kind(v.kind, static_cast<uint8_t>(CommandKind::Count));
	s.Bool(v.internal);
	s(v.tag);
	s(v.goalX);
	s(v.goalZ);
	s(v.x);
	s(v.z);
	s(v.speed);
}

template<class S> void FillFields(S& s, Ref<S, FillAnswer> v) {
	s.Kind(v.verdict, static_cast<uint8_t>(static_cast<uint8_t>(Reach::Unreachable) + 1));
	s.Bool(v.hasNearest);
	s(v.nx);
	s(v.nz);
	s.Bool(v.hasVisited);
	s(v.visited);
	s(v.cost);
	s(v.shape);
	s.Bool(v.offGrid);
	s.List(v.area, [](S& at, auto& cell) { at(cell); });
}

// the answers a record holds are written by its asked bits, so an unasked question takes no bytes
template<class S> void AnswerFields(S& s, Ref<S, TrackUnit> v) {
	if (v.asked & ASKED_FACTORY)
		s.Bool(v.inFactory);
	if (v.asked & ASKED_BOXED)
		s.Bool(v.boxed);
	if (v.asked & ASKED_INSIDE)
		s.Bool(v.inside);
	if (v.asked & ASKED_AHEAD) {
		s.List(v.ahead, [](S& at, auto& a) {
			at(a.unit);
			at(a.speed);
		});
	}
	if (v.asked & ASKED_FILL)
		FillFields(s, v.fill);
	if (v.asked & ASKED_ROUTE) {
		s.Bool(v.route.routeWaits);
		s(v.route.endStep);
		s.Bool(v.route.exactGoal);
	}
	if (v.asked & ASKED_HEIGHT)
		s(v.groundY);
	if (v.asked & ASKED_FRONT) {
		s.Bool(v.hasFrontTag);
		s(v.frontTag);
	}
	if (v.asked & ASKED_SHAPE)
		s(v.shape);
	if (v.asked & ASKED_KNOWN)
		s.Bool(v.known);
}

template<class S> void UnitFields(S& s, Ref<S, TrackUnit> v) {
	FactsFields(s, v.facts);
	s(v.asked);
	AnswerFields(s, v);
	s.List(v.probes, [](S& at, auto& probe) {
		at(probe.k);
		at(probe.x);
		at(probe.z);
		FillFields(at, probe.answer);
	});
}

template<class S> void InputFields(S& s, Ref<S, TrackInput> v) {
	s.Bool(v.hasInit);
	if (v.hasInit)
		InitFields(s, v.init);
	s(v.now);
	s.List(v.events, [](S& at, auto& event) { EventFields(at, event); });
	s.List(v.movers, [](S& at, auto& unit) { at(unit); });
	s.List(v.units, [](S& at, auto& unit) { UnitFields(at, unit); });
}

} // namespace

void Put(Trace::Bytes& bytes, const TrackInput& in) {
	Writing s{bytes};
	InputFields(s, in);
}

bool Get(Trace::ByteReader& bytes, TrackInput& in) {
	in = TrackInput{};
	Reading s{bytes};
	InputFields(s, in);
	const bool ratesOk = !in.hasInit || (in.init.stepsPerSecond >= 1 && in.init.maxUnits >= 0);
	return s.ok && ratesOk && !bytes.Failed() && bytes.Left() == 0;
}

void GiveTrackColumns(const TrackOutput& out, const TrackOrderIds& ids, Trace::Outputs& columns) {
	for (const TrackDue& due: out.due) {
		const Trace::ReplayColumns unit{columns, due.unit};
		unit("stale_due", due.stale, true);
		unit("giveup_due", due.giveUp, true);
	}
	for (const TrackStop& stop: out.stops) {
		const Trace::ReplayColumns unit{columns, stop.unit};
		unit("stop_x", stop.x, true);
		unit("stop_z", stop.z, true);
	}
	for (const Failure& failure: out.failed)
		Trace::ReplayColumns{columns, failure.unit}("order_failed", failure.step, true);
	for (const TrackOrder& order: out.orders) {
		const OrderIssue issue = ToIssue(order, ids);
		std::vector<float> values = {static_cast<float>(issue.id), static_cast<float>(issue.options)};
		values.insert(values.end(), issue.params.begin(), issue.params.begin() + issue.numParams);
		columns.Give("orders_given", {issue.unit, 0, 0}, values);
	}
}

} // namespace KT1::Core::Orders
