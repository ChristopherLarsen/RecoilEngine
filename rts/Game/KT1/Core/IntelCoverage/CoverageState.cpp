/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: see CoverageState.h.

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"

#include <algorithm>

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::IntelCoverage {

const char* const KIND_NAME[KINDS] = {"vision", "water_vision", "radar", "sonar", "omni", "stealth_radar", "stealth_sonar", "cloak_field", "jam_field"};
const Def State::none{};

Seen State::Change(int32_t a, int32_t u, Seen now) {
	Army& army = armies[a];
	const Seen was = army.Of(u);
	const bool contact = now == Seen::Contact;
	if ((was == Seen::Contact) != contact) {
		const int32_t c = (contacts.count(u) != 0 ? contacts[u] : 0) + (contact ? 1 : -1);
		if (c > 0) contacts[u] = c;
		else contacts.erase(u);
	}
	army.Set(u, now);
	return was;
}

Seen State::Remember(int32_t a, int32_t u) {
	Army& army = ArmyOf(a);
	if (army.Of(u) == Seen::Nothing) army.Set(u, Seen::None);
	return army.Of(u);
}

void State::ArmReset(int32_t u, int32_t step, int32_t sps) {
	jamReset[u] = {Steps(values[V::ResetCountStart], 1), step + Steps(values[V::ResetCountStep], sps)};
}

bool State::ResetStep(int32_t u, int32_t step, int32_t sps) {
	const auto it = jamReset.find(u);
	bool off = false;
	if (it != jamReset.end() && step >= it->second.at) {
		if (it->second.n <= 0) {
			jamReset.erase(it);
			jamGap[u] = step + Steps(values[V::ResetGap], sps);
			off = jamming.count(u) != 0;
		} else {
			--it->second.n;
			it->second.at += std::max(1, Steps(values[V::ResetCountStep], sps));
		}
	}
	return off;
}

bool State::React(int32_t unit, bool switchedOn, int32_t step, int32_t reactSteps, ReactSwitch which) {
	const int32_t u = unit | static_cast<int32_t>(which);
	if (reactSteps <= 0) {
		reactOff.erase(u);
		reactUntil.erase(u);
		return switchedOn;
	}
	if (!switchedOn) {
		reactOff.insert(u);
		reactUntil.erase(u);
		return false;
	}
	if (reactOff.erase(u) != 0) reactUntil[u] = step + reactSteps;
	const auto it = reactUntil.find(u);
	if (it == reactUntil.end()) return true;
	if (step < it->second) return false;
	reactUntil.erase(it);
	return true;
}

bool State::Recharge(int32_t unit, bool built, bool on, int32_t step, int32_t reactSteps, ReactSwitch which) {
	if (built) return React(unit, on, step, reactSteps, which);
	const int32_t u = unit | static_cast<int32_t>(which);
	reactOff.erase(u);
	reactUntil.erase(u);
	return false;
}

void State::UnitGiven(int32_t u) {
	fresh.insert(u);
	for (auto& [a, army] : armies) {
		if (army.Of(u) != Seen::Nothing) army.Set(u, Seen::Nothing);
		army.also.erase(u);
		army.known.erase(u);
	}
	contacts.erase(u);
	// A transfer removes the old owner's fakes. Its loss-of-sight timer must not reset the new owner's set.
	jamReset.erase(u);
	jamGap.erase(u);
	jamSlot.erase(u);
}

void State::UnitGone(int32_t u) {
	for (auto& [a, army] : armies) {
		if (army.Of(u) != Seen::Nothing) army.Set(u, Seen::Nothing);
		army.known.erase(u);
		army.also.erase(u);
	}
	contacts.erase(u);
	jamReset.erase(u);
	jamGap.erase(u);
	jamSlot.erase(u);
	reactUntil.erase(u);
	reactOff.erase(u);
	reactUntil.erase(u | static_cast<int32_t>(ReactSwitch::SeparateField));
	reactOff.erase(u | static_cast<int32_t>(ReactSwitch::SeparateField));
	spoof.erase(u);
	error.erase(u);
	fakeOf.erase(u);
	jamOffset.erase(u);
}

namespace {

using Registry::Reader;
using Registry::Writer;

void Put(Writer& w, const Def& d) {
	for (const bool b : {d.floater, d.canMove, d.onoff, d.cloak, d.mayCloak, d.air, d.hover, d.spoofs, d.spoofAsJammer}) w.Bool(b);
	w.F32(d.jamRadius); w.F32(d.jamRadiusMin); w.I32(d.fakes); w.F32(d.spoof); w.F32(d.react);
	for (const float r : d.r) w.F32(r);
}
bool Get(Reader& r, Def& d) {
	for (bool* b : {&d.floater, &d.canMove, &d.onoff, &d.cloak, &d.mayCloak, &d.air, &d.hover, &d.spoofs, &d.spoofAsJammer}) *b = r.Bool();
	d.jamRadius = r.F32(); d.jamRadiusMin = r.F32(); d.fakes = r.I32(); d.spoof = r.F32(); d.react = r.F32();
	for (float& v : d.r) v = r.F32();
	return r.Ok();
}

void Put(Writer& w, const Field& f) {
	w.Bool(f.has); w.F32(f.r); w.Bool(f.live); w.F32(f.dr);
	w.Bool(f.st.has);
	for (const float v : {f.st.x, f.st.z, f.st.f, f.st.r}) w.F32(v);
	w.I32(f.st.fresh); w.I32(f.st.stamps);
	Registry::PutCount(w, f.sh.hf.size());
	for (size_t i = 0; i < f.sh.hf.size(); ++i) { w.F32(f.sh.hf[i]); w.F32(f.sh.hx[i]); w.F32(f.sh.hz[i]); }
	w.Bool(f.sh.hasC);
	for (const float v : {f.sh.c, f.sh.g, f.sh.scx, f.sh.scz, f.sh.lcx, f.sh.lcz}) w.F32(v);
	w.I32(f.drawnFor);
	w.I32(f.pc.a); w.I32(f.pc.mark);
	for (const float v : {f.pc.x, f.pc.z, f.pc.r2, f.pc.ce}) w.F32(v);
	w.Bool(f.pc.placed);
}
bool Get(Reader& r, Field& f) {
	f.has = r.Bool(); f.r = r.F32(); f.live = r.Bool(); f.dr = r.F32();
	f.st.has = r.Bool();
	for (float* v : {&f.st.x, &f.st.z, &f.st.f, &f.st.r}) *v = r.F32();
	f.st.fresh = r.I32(); f.st.stamps = r.I32();
	size_t n = 0;
	if (!Registry::GetCount(r, n)) return false;
	f.sh.hf.assign(n, 0); f.sh.hx.assign(n, 0); f.sh.hz.assign(n, 0);
	for (size_t i = 0; i < n; ++i) { f.sh.hf[i] = r.F32(); f.sh.hx[i] = r.F32(); f.sh.hz[i] = r.F32(); }
	f.sh.hasC = r.Bool();
	for (float* v : {&f.sh.c, &f.sh.g, &f.sh.scx, &f.sh.scz, &f.sh.lcx, &f.sh.lcz}) *v = r.F32();
	f.drawnFor = r.I32();
	f.pc.a = r.I32(); f.pc.mark = r.I32();
	for (float* v : {&f.pc.x, &f.pc.z, &f.pc.r2, &f.pc.ce}) *v = r.F32();
	f.pc.placed = r.Bool();
	return r.Ok();
}

void Put(Writer& w, const Source& s) {
	for (size_t k = 0; k < KINDS; ++k) { w.F32(s.r[k]); w.Bool(s.has[k]); }
	for (const Field& f : s.field) Put(w, f);
	w.I32(s.landed); w.I32(s.under);
}
bool Get(Reader& r, Source& s) {
	for (size_t k = 0; k < KINDS; ++k) { s.r[k] = r.F32(); s.has[k] = r.Bool(); }
	for (Field& f : s.field) if (!Get(r, f)) return false;
	s.landed = static_cast<int8_t>(r.I32()); s.under = static_cast<int8_t>(r.I32());
	return r.Ok();
}

void PutIds(Writer& w, const std::set<int32_t>& ids) {
	Registry::PutCount(w, ids.size());
	for (const int32_t u : ids) w.I32(u);
}
bool GetIds(Reader& r, std::set<int32_t>& ids) {
	return Registry::GetIds(r, [&ids](int32_t u) { ids.insert(u); return u >= 0; });
}

void Put(Writer& w, const Army& a) {
	Registry::PutCount(w, a.st.size());
	for (const Seen s : a.st) w.U8(static_cast<uint8_t>(s));
	PutIds(w, a.also);
	PutIds(w, a.known);
}
bool Get(Reader& r, Army& a, size_t maxUnits) {
	size_t n = 0;
	if (!Registry::GetCount(r, n, 1) || n > maxUnits) return false;
	a.st.assign(n, Seen::Nothing);
	for (Seen& s : a.st) {
		const auto v = static_cast<int8_t>(r.U8());
		if (v < -1 || v > static_cast<int8_t>(Seen::Sight)) return false;
		s = static_cast<Seen>(v);
	}
	return GetIds(r, a.also) && GetIds(r, a.known);
}

void Put(Writer& w, const Plan& p) {
	for (const bool b : {p.stagger, p.production}) w.Bool(b);
	for (const int32_t v : {p.SG, p.RT, p.FG}) w.I32(v);
	for (const float v : {p.lagEnter, p.lagLeave, p.redrawFraction}) w.F32(v);
}
void Get(Reader& r, Plan& p) {
	for (bool* b : {&p.stagger, &p.production}) *b = r.Bool();
	for (int32_t* v : {&p.SG, &p.RT, &p.FG}) *v = r.I32();
	for (float* v : {&p.lagEnter, &p.lagLeave, &p.redrawFraction}) *v = r.F32();
}

} // namespace

void Save(const State& s, Writer& w) {
	for (const float v : s.values.v) w.F32(v);
	Put(w, s.plan);
	for (const bool b : {s.planned, s.exact, s.reqRaster, s.cellRule}) w.Bool(b);
	Registry::PutCount(w, s.defs.size());
	for (const Def& d : s.defs) Put(w, d);
	s.book.Save(w);
	PutIds(w, s.fresh);
	Registry::PutMap(w, s.sources, [&w](const Source& v) { Put(w, v); });
	PutIds(w, s.built);
	Registry::PutMap(w, s.armies, [&w](const Army& v) { Put(w, v); });
	const auto number = [&w](int32_t v) { w.I32(v); };
	Registry::PutMap(w, s.contacts, number);
	Registry::PutMap(w, s.fakeOf, number);
	Registry::PutMap(w, s.blips, [&w](const std::vector<int32_t>& v) {
		Registry::PutCount(w, v.size());
		for (const int32_t b : v) w.I32(b);
	});
	PutIds(w, s.jammers);
	PutIds(w, s.jamming);
	Registry::PutMap(w, s.jamReset, [&w](const Reset& v) { w.I32(v.n); w.I32(v.at); });
	Registry::PutMap(w, s.jamGap, number);
	Registry::PutMap(w, s.reactUntil, number);
	PutIds(w, s.reactOff);
	Registry::PutMap(w, s.jamSlot, number);
	const auto pair = [&w](const std::array<float, 2>& v) { w.F32(v[0]); w.F32(v[1]); };
	Registry::PutMap(w, s.spoof, pair);
	Registry::PutMap(w, s.error, pair);
	Registry::PutMap(w, s.jamOffset, pair);
	Registry::PutMap(w, s.groupKey, [&w](const std::string& v) { w.Str(v); });
	Registry::PutCount(w, s.cloaked.size());
	for (const uint8_t v : s.cloaked) w.U8(v);
	w.I32(s.stamp);
	w.Bool(s.started);
	for (const float v : s.indexCell) w.F32(v);
	w.F32(s.fieldCell);
}

bool Load(State& s, size_t maxUnits, Reader& r) {
	for (float& v : s.values.v) v = r.F32();
	Get(r, s.plan);
	for (bool* b : {&s.planned, &s.exact, &s.reqRaster, &s.cellRule}) *b = r.Bool();
	size_t n = 0;
	if (!Registry::GetCount(r, n)) return false;
	s.defs.assign(n, Def{});
	for (Def& d : s.defs) if (!Get(r, d)) return false;
	if (!s.book.Load(r) || !GetIds(r, s.fresh)) return false;
	if (!Registry::GetMap(r, s.sources, [&r](int32_t, Source& v) { return Get(r, v); })) return false;
	if (!GetIds(r, s.built)) return false;
	if (!Registry::GetMap(r, s.armies, [&r, maxUnits](int32_t, Army& v) { return Get(r, v, maxUnits); })) return false;
	const auto number = [&r](int32_t, int32_t& v) { v = r.I32(); return true; };
	if (!Registry::GetMap(r, s.contacts, number) || !Registry::GetMap(r, s.fakeOf, number)) return false;
	if (!Registry::GetMap(r, s.blips, [&r](int32_t, std::vector<int32_t>& v) {
		size_t count = 0;
		if (!Registry::GetCount(r, count)) return false;
		v.assign(count, 0);
		for (int32_t& b : v) b = r.I32();
		return true;
	})) return false;
	if (!GetIds(r, s.jammers) || !GetIds(r, s.jamming)) return false;
	if (!Registry::GetMap(r, s.jamReset, [&r](int32_t, Reset& v) { v.n = r.I32(); v.at = r.I32(); return true; })) return false;
	if (!Registry::GetMap(r, s.jamGap, number) || !Registry::GetMap(r, s.reactUntil, number) || !GetIds(r, s.reactOff)) return false;
	if (!Registry::GetMap(r, s.jamSlot, number)) return false;
	const auto pair = [&r](int32_t, std::array<float, 2>& v) { v[0] = r.F32(); v[1] = r.F32(); return true; };
	if (!Registry::GetMap(r, s.spoof, pair) || !Registry::GetMap(r, s.error, pair)) return false;
	if (!Registry::GetMap(r, s.jamOffset, pair)) return false;
	if (!Registry::GetMap(r, s.groupKey, [&r](int32_t, std::string& v) { v = r.Str(); return true; })) return false;
	if (!Registry::GetCount(r, n, 1)) return false;
	s.cloaked.assign(n, 0);
	for (uint8_t& v : s.cloaked) v = r.U8();
	s.stamp = r.I32();
	s.started = r.Bool();
	for (float& v : s.indexCell) v = r.F32();
	s.fieldCell = r.F32();
	return r.Ok();
}

} // namespace KT1::Core::IntelCoverage
