/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the trace form of the walk's plain values, field by field (a struct copy's padding would differ):
// one definition for the recorder and the replay. Used by Replay.cpp, Replayer.cpp and the walk cases only. No engine include.

#ifndef KT1_CORE_BUILD_STEPS_REPLAY_FIELDS_H
#define KT1_CORE_BUILD_STEPS_REPLAY_FIELDS_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/BuildSteps/Replay.h"

namespace KT1::Core::BuildSteps::Fields {

constexpr uint32_t MOST = 1u << 20;      // DESIGN: a longer list is a damaged row

struct Put {
	Trace::Bytes& bytes;
	void operator()(bool v) { bytes.Put(static_cast<uint8_t>(v ? 1 : 0)); }
	void operator()(int32_t v) { bytes.Put(v); }
	void operator()(uint32_t v) { bytes.Put(v); }
	void operator()(float v) { bytes.Put(v); }
	template<class T> void List(std::vector<T>& list) {
		bytes.Put(static_cast<uint32_t>(list.size()));
		for (T& item : list) Each(*this, item);
	}
};

struct Get {
	Trace::ByteReader& bytes;
	void operator()(bool& v) { v = bytes.Get<uint8_t>() != 0; }
	void operator()(int32_t& v) { v = bytes.Get<int32_t>(); }
	void operator()(uint32_t& v) { v = bytes.Get<uint32_t>(); }
	void operator()(float& v) { v = bytes.Get<float>(); }
	template<class T> void List(std::vector<T>& list) {
		const uint32_t n = bytes.Get<uint32_t>();
		list.clear();
		if (n > MOST || n > bytes.Left()) return;
		list.resize(n);
		for (T& item : list) Each(*this, item);
	}
};

template<class S> void Each(S& s, int32_t& v) { s(v); }
template<class S, class T> void Each(S& s, T& v) { v.Visit(s); }
// Unit reads are individual trace rows. Keep the original row when neither veto is present and the unit is not
// airborne; an older trace's row ends before the vetoes or before airborne, and both read as false.
inline void Each(Put& s, UnitFacts& v) {
	v.Visit(s);
	if (v.noCapture || v.noReclaim || v.airborne) { s(v.noCapture); s(v.noReclaim); }
	if (v.airborne) s(v.airborne);
}
inline void Each(Get& s, UnitFacts& v) {
	v.Visit(s);
	if (s.bytes.Left() > 0) { s(v.noCapture); s(v.noReclaim); }
	if (s.bytes.Left() > 0) s(v.airborne);
}
template<class S> void Each(S& s, std::pair<int32_t, float>& v) {
	s(v.first);
	s(v.second);
}
template<class S> void Each(S& s, Core::Placement::Deposit& v) {
	s(v.x);
	s(v.z);
	s(v.nx);
	s(v.nz);
}
template<class S> void Each(S& s, Amounts& v) {
	s(v.m);
	s(v.e);
}

// God Mode's armies end the row of the facts, and only where there are any: an older trace's row has none
inline void Quick(Put& s, std::vector<std::pair<int32_t, float>>& list) { if (!list.empty()) s.List(list); }
inline void Quick(Get& s, std::vector<std::pair<int32_t, float>>& list) { if (s.bytes.Left() > 0) s.List(list); }

// the fields of an input its op carries
template<class S> void Input(S& s, Core::BuildSteps::Input& in) {
	s(in.unit); s(in.other); s(in.def); s(in.otherDef); s(in.now); s(in.value); s(in.on);
	if (in.op == Op::Values) in.values.Visit(s);
	if (in.op == Op::Facts) {
		s.List(in.facts.refused);
		s.List(in.facts.guardRepair);
		s.List(in.facts.carriers);
		s.List(in.facts.frozen);
		s.List(in.facts.fixed);
		Quick(s, in.facts.quick);
	}
	if (in.op == Op::Points || in.op == Op::HydroPoints) s.List(in.points);
}

template<class S> void Command(S& s, CommandAsk& ask) {
	s(ask.unit); s(ask.command); s(ask.queued); s(ask.params);
	for (float& p : ask.p) s(p);
}

template<class S> void Creation(S& s, CreationAsk& ask) {
	s(ask.def); s(ask.placed); s(ask.x); s(ask.z); s(ask.facing);
}

// a world write as its Return row holds it: the recorder puts what the engine was given, the replayer compares what the
// replayed walk gives
template<class... A> void Arguments(Trace::Bytes& bytes, Write which, A... args) {
	bytes.Put(static_cast<uint8_t>(which));
	Put put{bytes};
	const auto one = [&put](auto value) {
		if constexpr (requires { put(value); }) put(value);
		else Each(put, value);
	};
	(one(args), ...);
}

} // namespace KT1::Core::BuildSteps::Fields

#endif
