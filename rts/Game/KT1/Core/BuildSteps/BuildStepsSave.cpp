/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps core: the saved-game chunk (BuildStepsSave.h). No engine include.

#include "Game/KT1/Core/BuildSteps/BuildStepsSave.h"

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::BuildSteps {

using Registry::GetCount;
using Registry::GetIds;
using Registry::GetMap;
using Registry::GetSparse;
using Registry::InRange;
using Registry::PutCount;
using Registry::PutIds;
using Registry::PutMap;
using Registry::PutSparse;
using Registry::Reader;
using Registry::Writer;

namespace {

constexpr size_t DEPOSIT_BYTES = 16;   // DESIGN: one point, the bytes Save writes
constexpr size_t PAIR_BYTES = 12;      // DESIGN: one pair hold, the bytes Save writes

struct PutField {
	Writer& w;
	void operator()(float v) const { w.F32(v); }
	void operator()(int32_t v) const { w.I32(v); }
};

struct GetField {
	Reader& r;
	void operator()(float& v) const { v = r.F32(); }
	void operator()(int32_t& v) const { v = r.I32(); }
};

void Put(Writer& w, const Amounts& a) { w.F32(a.m); w.F32(a.e); }
void Get(Reader& r, Amounts& a) { a.m = r.F32(); a.e = r.F32(); }

void Put(Writer& w, const Watch& v) {
	w.I32(v.unit); w.F32(v.x); w.F32(v.z); w.F32(v.radius); w.F32(v.extraS); w.F32(v.idealS); w.F32(v.released);
}
void Get(Reader& r, Watch& v) {
	v.unit = r.I32(); v.x = r.F32(); v.z = r.F32(); v.radius = r.F32(); v.extraS = r.F32(); v.idealS = r.F32();
	v.released = r.F32();
}

void Put(Writer& w, const Event& e) {
	w.U8(static_cast<uint8_t>(e.kind)); w.I32(e.unit); w.I32(e.other); w.I32(e.team); w.Bool(e.finished); w.I32(e.step);
}
bool Get(Reader& r, Event& e) {
	const uint8_t kind = r.U8();
	if (kind > static_cast<uint8_t>(EventKind::UnitReclaimed)) return false;
	e.kind = static_cast<EventKind>(kind);
	e.unit = r.I32(); e.other = r.I32(); e.team = r.I32(); e.finished = r.Bool(); e.step = r.I32();
	return r.Ok();
}

// a hold as saved; false: no such hold
bool GetHold(Reader& r, Hold& hold) {
	const uint8_t value = r.U8();
	if (value > static_cast<uint8_t>(TECH)) return false;
	hold = static_cast<Hold>(value);
	return true;
}

// Walk's records are private to it: the templates take them as SaveAccess hands them in
template<class U> void PutUnit(Writer& w, const U& u) {
	w.F32(u.rate); w.I32(u.exitSince); w.I32(u.builtBy); w.I32(u.fixedStep); w.I32(u.workedStep); w.I32(u.workedTarget);
	w.I32(u.workSeen); w.I32(u.workSent); w.U8(static_cast<uint8_t>(u.holdNow)); w.U8(static_cast<uint8_t>(u.holdSent));
	w.Bool(u.builder); w.Bool(u.workedFeature); w.Bool(u.worked); w.Bool(u.fullNow); w.Bool(u.fullSent); w.Bool(u.refused);
	w.Bool(u.guardRepair); w.Bool(u.carrier); w.Bool(u.frozen); w.I32(u.def); w.I32(u.reclaimStep); w.I32(u.captureStep);
}

template<class U> bool GetUnit(Reader& r, U& u) {
	u.rate = r.F32(); u.exitSince = r.I32(); u.builtBy = r.I32(); u.fixedStep = r.I32(); u.workedStep = r.I32();
	u.workedTarget = r.I32(); u.workSeen = r.I32(); u.workSent = static_cast<int16_t>(r.I32());
	if (!GetHold(r, u.holdNow) || !GetHold(r, u.holdSent)) return false;
	u.builder = r.Bool(); u.workedFeature = r.Bool(); u.worked = r.Bool(); u.fullNow = r.Bool(); u.fullSent = r.Bool();
	u.refused = r.Bool(); u.guardRepair = r.Bool(); u.carrier = r.Bool(); u.frozen = r.Bool();
	u.def = r.I32(); u.reclaimStep = r.I32(); u.captureStep = r.I32();
	return r.Ok();
}

template<class T> void PutTeam(Writer& w, const T& t) {
	w.F32(t.gain); w.F32(t.gainE); w.F32(t.total); w.F32(t.totalE); w.F32(t.fixed); w.I32(t.full); w.I32(t.fullSent);
	w.Bool(t.hasGain); w.Bool(t.hasGainE); w.Bool(t.isFixed);
}

template<class T> void GetTeam(Reader& r, T& t) {
	t.gain = r.F32(); t.gainE = r.F32(); t.total = r.F32(); t.totalE = r.F32(); t.fixed = r.F32(); t.full = r.I32();
	t.fullSent = r.I32(); t.hasGain = r.Bool(); t.hasGainE = r.Bool(); t.isFixed = r.Bool();
}

} // namespace

// ---- the parts

void SaveAccess::Save(const Latency& s, Writer& w) {
	PutSparse(w, s.work, [](const Latency::State& x) { return x.key.kind != WorkKind::None || x.since != 0 || x.last != 0 || x.unfolded || x.angle != 0; },
		[&w](const Latency::State& x) {
			w.U8(static_cast<uint8_t>(x.key.kind)); w.I32(x.key.target); w.I32(x.since); w.I32(x.last);
			w.Bool(x.unfolded); w.Bool(x.waiting); w.Bool(x.building); w.F32(x.unfolding); w.F32(x.angle); w.I32(x.armLast);   // DS-000119
		});
}

bool SaveAccess::Load(Latency& s, Reader& r, uint32_t version) {
	return GetSparse(r, s.work, [&r, version](Latency::State& x) {
		const uint8_t kind = r.U8();
		if (kind > static_cast<uint8_t>(WorkKind::Capture)) return false;
		x.key.kind = static_cast<WorkKind>(kind);
		x.key.target = r.I32(); x.since = r.I32(); x.last = r.I32();
		if (version >= 4) {   // DS-000119
			x.unfolded = r.Bool(); x.waiting = r.Bool(); x.building = r.Bool(); x.unfolding = r.F32(); x.angle = r.F32(); x.armLast = r.I32();
		}
		return true;
	});
}

void SaveAccess::Save(const Rolloff& s, Writer& w) {
	PutSparse(w, s.factories, [](const Rolloff::State& x) { return x.watching || x.nextCheck != 0 || x.until != 0; },
		[&w](const Rolloff::State& x) { Put(w, x.watch); w.F32(x.nextCheck); w.F32(x.until); w.Bool(x.watching); });
}

bool SaveAccess::Load(Rolloff& s, Reader& r) {
	return GetSparse(r, s.factories, [&r](Rolloff::State& x) {
		Get(r, x.watch);
		x.nextCheck = r.F32(); x.until = r.F32(); x.watching = r.Bool();
		return true;
	});
}

void SaveAccess::Save(const Paid& s, Writer& w) {
	PutSparse(w, s.paid, [](const Paid::Entry& x) { return x.set; }, [&w](const Paid::Entry& x) { Put(w, x.amounts); });
}

bool SaveAccess::Load(Paid& s, Reader& r) {
	return GetSparse(r, s.paid, [&r](Paid::Entry& x) {
		Get(r, x.amounts);
		x.set = true;
		return true;
	});
}

void SaveAccess::Save(const Capture& s, Writer& w) {
	PutMap(w, s.targets, [&w](const Capture::Target& t) {
		PutMap(w, t.by, [&w](float added) { w.F32(added); });
		w.F32(t.progress); w.F32(t.prepaid); w.I32(t.seen); w.I32(t.team); w.Bool(t.hasProgress); w.Bool(t.prepaid > 0);
	});
	PutSparse(w, s.of, [](UnitId target) { return target != NONE; }, [&w](UnitId target) { w.I32(target); });
}

bool SaveAccess::Load(Capture& s, Reader& r) {
	const size_t units = s.of.size();
	const bool targets = GetMap(r, s.targets, [&](UnitId id, Capture::Target& t) {
		const bool captors = GetMap(r, t.by, [&](UnitId captor, float& added) {
			added = r.F32();
			return InRange(captor, units);
		});
		t.progress = r.F32();
		const float prepaid = r.F32();
		t.seen = r.I32(); t.team = r.I32(); t.hasProgress = r.Bool();
		// Legacy v2 saves always cleared hasRoom between steps, leaving an unused room value behind.
		t.prepaid = r.Bool() ? prepaid : 0.0f;
		return captors && InRange(id, units);
	});
	return targets && GetSparse(r, s.of, [&](UnitId& target) {
		target = r.I32();
		return InRange(target, units);
	});
}

// ---- the walk

void SaveAccess::Save(const Walk& s, Writer& w) {
	w.Bool(s.stage != Walk::Stage::Idle);   // inside a step: refused at load
	PutCount(w, s.units.size());
	PutCount(w, s.teams.size());
	PutCount(w, s.defs.size());
	Values values = s.values;
	values.Visit(PutField{w});
	const Walk::Unit fresh;
	PutSparse(w, s.units, [&fresh](const Walk::Unit& u) { return !(u == fresh); }, [&w](const Walk::Unit& u) { PutUnit(w, u); });
	for (const Walk::Team& t : s.teams) PutTeam(w, t);
	for (const Core::SortedIdList* list : {&s.builders, &s.reclaimers, &s.captors, &s.newUnits, &s.holding, &s.full,
			&s.shownHold, &s.shownWork, &s.shownFull, &s.finishing})
		PutIds(w, *list);
	Save(s.latency, w);
	Save(s.rolloff, w);
	Save(s.paid, w);
	Save(s.capture, w);
	PutMap(w, s.capture.bank, [&w](float held) { w.F32(held); });
	PutMap(w, s.unitReclaim, [&w](UnitId target) { w.I32(target); });
	PutMap(w, s.toWreck, [&w](const std::vector<UnitId>& builders) {   // in the order they are sent on
		PutCount(w, builders.size());
		for (const UnitId b : builders) w.I32(b);
	});
	PutMap(w, s.wrecks, [&w](const Walk::Wreck& x) { w.Bool(x.made); w.I32(x.feature); });
	PutMap(w, s.wreckValue, [&w](const Amounts& a) { Put(w, a); });
	PutMap(w, s.wreckMult, [&w](float mult) { w.F32(mult); });
	PutCount(w, s.pairHold.size());
	for (const auto& [pair, seconds] : s.pairHold) { w.I32(pair.first); w.I32(pair.second); w.F32(seconds); }
	PutMap(w, s.idealClear, [&w](float seconds) { w.F32(seconds); });
	PutCount(w, s.points.size());
	for (const Core::Placement::Deposit& p : s.points) { w.F32(p.x); w.F32(p.z); w.I32(p.nx); w.I32(p.nz); }
	PutCount(w, s.hydroPoints.size());
	for (const Core::Placement::Deposit& p : s.hydroPoints) { w.F32(p.x); w.F32(p.z); w.I32(p.nx); w.I32(p.nz); }
	PutCount(w, s.jobs.size());
	for (const Walk::Job& j : s.jobs) {
		w.U8(static_cast<uint8_t>(j.kind)); w.I32(j.builder); w.I32(j.target); w.F32(j.part); w.F32(j.gain); Put(w, j.cost);
	}
	PutCount(w, s.events.size());
	for (const Event& e : s.events) Put(w, e);
	PutCount(w, s.drained);
	for (const UnitId b : s.builders) {
		const Walk::Unit& u = s.At(b);
		if (u.workedFeature) w.F32(u.wreckRate);
	}
}

bool SaveAccess::Load(Walk& s, Reader& r, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	if (r.Bool() || s.stage != Walk::Stage::Idle) return false;
	const uint32_t units = r.U32();
	const uint32_t teams = r.U32();
	const uint32_t defs = r.U32();
	if (!r.Ok() || units != s.units.size() || teams != s.teams.size() || defs != s.defs.size()) return false;
	Values values;
	values.Visit(GetField{r});
	if (!r.Ok() || values.settleSteps < 1 || values.stepsPerSecond < 1 || !(values.settlesPerSecond > 0)) return false;
	s.values = values;
	s.rolloff.SetTimes(s.Times());
	s.capture.SetGrace(s.values.captureGrace);
	if (!GetSparse(r, s.units, [&r](Walk::Unit& u) { return GetUnit(r, u); })) return false;
	for (Walk::Team& t : s.teams) GetTeam(r, t);
	for (Core::SortedIdList* list : {&s.builders, &s.reclaimers, &s.captors, &s.newUnits, &s.holding, &s.full, &s.shownHold,
			&s.shownWork, &s.shownFull, &s.finishing}) {
		list->Clear();
		if (!GetIds(r, [&](UnitId id) { return s.Valid(id) && list->Insert(id); })) return false;
	}
	if (!Load(s.latency, r, version) || !Load(s.rolloff, r) || !Load(s.paid, r) || !Load(s.capture, r)) return false;
	s.capture.bank.clear();
	if (version >= 5 && !GetMap(r, s.capture.bank, [&](UnitId captor, float& held) {
			held = r.F32();
			return s.Valid(captor);
		})) return false;
	if (!GetMap(r, s.unitReclaim, [&](UnitId builder, UnitId& target) {
			target = r.I32();
			return s.Valid(builder);
		})) return false;
	if (!GetMap(r, s.toWreck, [&](UnitId, std::vector<UnitId>& builders) {
			size_t n = 0;
			if (!GetCount(r, n)) return false;
			for (size_t i = 0; i < n; ++i) {
				builders.push_back(r.I32());
				if (!s.Valid(builders.back())) return false;
			}
			return true;
		})) return false;
	if (!GetMap(r, s.wrecks, [&r](UnitId, Walk::Wreck& x) { x.made = r.Bool(); x.feature = r.I32(); return true; })) return false;
	if (!GetMap(r, s.wreckValue, [&r](int32_t, Amounts& a) { Get(r, a); return true; })) return false;
	if (!GetMap(r, s.wreckMult, [&r](int32_t, float& mult) { mult = r.F32(); return true; })) return false;
	size_t n = 0;
	if (!GetCount(r, n, PAIR_BYTES)) return false;
	s.pairHold.clear();
	for (size_t i = 0; i < n; ++i) {
		const int32_t factory = r.I32();
		const int32_t unit = r.I32();
		const std::pair<int32_t, int32_t> key{factory, unit};
		if (!s.pairHold.empty() && !(s.pairHold.rbegin()->first < key)) return false;
		s.pairHold[key] = r.F32();
	}
	if (!GetMap(r, s.idealClear, [&r](int32_t, float& seconds) { seconds = r.F32(); return true; })) return false;
	if (!GetCount(r, n, DEPOSIT_BYTES)) return false;
	s.points.assign(n, {});
	for (Core::Placement::Deposit& p : s.points) { p.x = r.F32(); p.z = r.F32(); p.nx = r.I32(); p.nz = r.I32(); }
	if (!GetCount(r, n, DEPOSIT_BYTES)) return false;
	s.hydroPoints.assign(n, {});
	for (Core::Placement::Deposit& p : s.hydroPoints) { p.x = r.F32(); p.z = r.F32(); p.nx = r.I32(); p.nz = r.I32(); }
	if (!GetCount(r, n)) return false;
	s.jobs.clear();
	for (size_t i = 0; i < n; ++i) {
		Walk::Job j;
		const uint8_t kind = r.U8();
		if (kind > static_cast<uint8_t>(Walk::JobKind::CaptureOwn)) return false;
		j.kind = static_cast<Walk::JobKind>(kind);
		j.builder = r.I32(); j.target = r.I32(); j.part = r.F32(); j.gain = r.F32(); Get(r, j.cost);
		if (!r.Ok() || !s.Valid(j.builder) || !s.Valid(j.target)) return false;
		s.jobs.push_back(j);
	}
	if (!GetCount(r, n)) return false;
	s.events.clear();
	for (size_t i = 0; i < n; ++i) {
		Event e;
		if (!Get(r, e)) return false;
		s.events.push_back(e);
	}
	s.drained = r.U32();
	for (const UnitId b : s.builders) {
		Walk::Unit& u = s.At(b);
		if (u.workedFeature) u.wreckRate = version == 2 ? u.rate : r.F32();
	}
	return r.Ok() && s.drained <= s.events.size();
}

} // namespace KT1::Core::BuildSteps
