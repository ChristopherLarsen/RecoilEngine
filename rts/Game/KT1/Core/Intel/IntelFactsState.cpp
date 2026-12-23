/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the state of rule IntelFacts and its part of a saved game (IntelFactsState.h). Standard library only.

#include "IntelFactsState.h"

#include <string>
#include <utility>

namespace KT1::IntelFactsCore {

namespace {

using Core::Registry::Reader;
using Core::Registry::Writer;

constexpr size_t MOST = 1u << 16;   // DESIGN: above the engine's unit limit (32000), so above any unit, slot or def count
// DESIGN: the fewest bytes Save writes per shot record entry, per fresh id, per def flag, and per changed unit, source or
// slot (its index and at least one byte)
constexpr size_t SHOT_BYTES = 12, ID_BYTES = 4, FLAG_BYTES = 1, ENTRY_BYTES = 5;

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
bool GetCount(Reader& r, size_t& n, size_t each) {
	n = r.U32();
	return r.Ok() && n <= MOST && r.Fits(n, each);
}

// ---- one value each ----

void Put(Writer& w, const Stamped& s) {
	w.Bool(s.has); w.F32(s.x); w.F32(s.z); w.F32(s.f); w.F32(s.r); w.I32(s.fresh); w.I32(s.stamps);
}
bool Get(Reader& r, Stamped& s) {
	s.has = r.Bool(); s.x = r.F32(); s.z = r.F32(); s.f = r.F32(); s.r = r.F32(); s.fresh = r.I32(); s.stamps = r.I32();
	return r.Ok() && s.fresh >= -1 && s.fresh <= 1;
}

void Put(Writer& w, const Shots& s) {
	PutCount(w, s.hf.size());
	for (size_t i = 0; i < s.hf.size(); ++i) { w.F32(s.hf[i]); w.F32(s.hx[i]); w.F32(s.hz[i]); }
	w.Bool(s.hasC); w.F32(s.c); w.F32(s.g); w.F32(s.scx); w.F32(s.scz); w.F32(s.lcx); w.F32(s.lcz);
}
bool Get(Reader& r, Shots& s) {
	size_t n = 0;
	if (!GetCount(r, n, SHOT_BYTES)) return false;
	s.hf.assign(n, 0.0f); s.hx.assign(n, 0.0f); s.hz.assign(n, 0.0f);
	for (size_t i = 0; i < n; ++i) { s.hf[i] = r.F32(); s.hx[i] = r.F32(); s.hz[i] = r.F32(); }
	s.hasC = r.Bool(); s.c = r.F32(); s.g = r.F32(); s.scx = r.F32(); s.scz = r.F32(); s.lcx = r.F32(); s.lcz = r.F32();
	return r.Ok();
}

void Put(Writer& w, const Placed& p) {
	w.I32(p.a); w.I32(p.mark); w.F32(p.x); w.F32(p.z); w.F32(p.r2); w.F32(p.ce); w.Bool(p.placed);
}
bool Get(Reader& r, Placed& p) {
	p.a = r.I32(); p.mark = r.I32(); p.x = r.F32(); p.z = r.F32(); p.r2 = r.F32(); p.ce = r.F32(); p.placed = r.Bool();
	return r.Ok();
}

void Put(Writer& w, const Sens& c) {
	w.Bool(c.has); w.F32(c.r); w.Bool(c.hasDr); w.F32(c.dr);
	Put(w, c.st); Put(w, c.sh); Put(w, c.pc);
	w.Bool(c.trail); w.F32(c.tlx); w.F32(c.tlz); w.F32(c.tr2); w.F32(c.tce);
}
bool Get(Reader& r, Sens& c) {
	c.has = r.Bool(); c.r = r.F32(); c.hasDr = r.Bool(); c.dr = r.F32();
	if (!Get(r, c.st) || !Get(r, c.sh) || !Get(r, c.pc)) return false;
	c.trail = r.Bool(); c.tlx = r.F32(); c.tlz = r.F32(); c.tr2 = r.F32(); c.tce = r.F32();
	return r.Ok();
}

void Put(Writer& w, const Src& s) {
	w.Bool(s.present); w.Bool(s.hasV); w.Bool(s.hasW); w.Bool(s.nv); w.Bool(s.anySens);
	w.F32(s.vr); w.F32(s.wr);
	w.Bool(s.hasDr); w.F32(s.dr);
	Put(w, s.st); Put(w, s.sh);
	w.Bool(s.hasRk); w.F32(s.rkx); w.F32(s.rkz); w.F32(s.rdr); w.I32(s.rda);
	w.I32(s.landed); w.I32(s.under);
	w.I32(s.slotA); w.I32(s.mark);
	w.Bool(s.trail); w.F32(s.tlx); w.F32(s.tlz);
	w.Bool(s.calm);
	w.Bool(s.upOff); w.F32(s.scale);
	w.F32(s.grow); w.Bool(s.defDone);
	for (const Sens& c : s.sens) Put(w, c);
	w.F32(s.grow); w.Bool(s.defDone);   // v2: appended at the end
}
void Put(Writer& w, const Core::Intel::UnitWait& u) { w.U8(u.off); w.U8(u.live); w.U8(u.waiting); w.I32(u.until); }
bool Get(Reader& r, Core::Intel::UnitWait& u) {
	u.off = r.U8(); u.live = r.U8(); u.waiting = r.U8(); u.until = r.I32();
	return r.Ok() && u.Sound();
}
bool Get(Reader& r, Src& s, bool ownWaits = false) {   // ownWaits: before v4 each source kept its own two
	s.present = r.Bool(); s.hasV = r.Bool(); s.hasW = r.Bool(); s.nv = r.Bool(); s.anySens = r.Bool();
	s.vr = r.F32(); s.wr = r.F32();
	s.hasDr = r.Bool(); s.dr = r.F32();
	if (!Get(r, s.st) || !Get(r, s.sh)) return false;
	s.hasRk = r.Bool(); s.rkx = r.F32(); s.rkz = r.F32(); s.rdr = r.F32(); s.rda = r.I32();
	s.landed = r.I32(); s.under = r.I32();
	s.slotA = r.I32(); s.mark = r.I32();
	s.trail = r.Bool(); s.tlx = r.F32(); s.tlz = r.F32();
	s.calm = r.Bool();
	s.upOff = r.Bool(); s.scale = r.F32();
	if (ownWaits) { r.I32(); r.I32(); }
	s.grow = r.F32(); s.defDone = r.Bool();
	for (Sens& c : s.sens) if (!Get(r, c)) return false;
	if (ownWaits) { r.I32(); r.I32(); }
	s.grow = r.F32(); s.defDone = r.Bool();   // v2: appended at the end
	if (ownWaits) { r.I32(); r.Bool(); r.I32(); }
	// landed and under: -1 not yet sent, else the 0 or 1 sent
	return r.Ok() && s.landed >= -1 && s.landed <= 1 && s.under >= -1 && s.under <= 1;
}

void Put(Writer& w, const Unit& u) { w.Bool(u.fresh); w.Bool(u.built); w.Bool(u.nv); w.I32(u.slot); }
bool Get(Reader& r, Unit& u) {
	u.fresh = r.Bool(); u.built = r.Bool(); u.nv = r.Bool(); u.slot = r.I32();
	return r.Ok();
}

void Put(Writer& w, const Row& o) {
	w.F32(o.px); w.F32(o.pz); w.F32(o.py); w.I32(o.def); w.I32(o.own);
	w.F32(o.fcx); w.F32(o.fcz); w.F32(o.ccx); w.F32(o.ccz);
	w.F32(o.vkey); w.F32(o.skey); w.F32(o.fk); w.F32(o.ck); w.F32(o.fb); w.F32(o.cb);
	w.Bool(o.sub); w.Bool(o.landed);
}
bool Get(Reader& r, Row& o) {
	o.px = r.F32(); o.pz = r.F32(); o.py = r.F32(); o.def = r.I32(); o.own = r.I32();
	o.fcx = r.F32(); o.fcz = r.F32(); o.ccx = r.F32(); o.ccz = r.F32();
	o.vkey = r.F32(); o.skey = r.F32(); o.fk = r.F32(); o.ck = r.F32(); o.fb = r.F32(); o.cb = r.F32();
	o.sub = r.Bool(); o.landed = r.Bool();
	return r.Ok();
}

void Put(Writer& w, const SlotRec& s) { w.I32(s.u); w.I32(s.readU); w.Bool(s.hasRow); Put(w, s.row); }
bool Get(Reader& r, SlotRec& s) {
	s.u = r.I32(); s.readU = r.I32(); s.hasRow = r.Bool();
	return r.Ok() && Get(r, s.row);
}

void PutFlags(Writer& w, const std::vector<uint8_t>& v) {
	PutCount(w, v.size());
	for (const uint8_t b : v) w.U8(b);
}
bool GetFlags(Reader& r, std::vector<uint8_t>& v) {
	size_t n = 0;
	if (!GetCount(r, n, FLAG_BYTES)) return false;
	v.assign(n, 0);
	for (uint8_t& b : v) b = r.U8();
	return r.Ok();
}

void Put(Writer& w, const Cfg& c) {
	const Geometry& g = c.rules.geo;
	w.F32(g.fe); w.F32(g.ce); w.F32(g.fnx); w.F32(g.fnz); w.F32(g.cnx); w.F32(g.cnz);
	w.F32(g.FB); w.F32(g.CB); w.F32(g.VS); w.F32(g.SS); w.F32(g.MU);
	const Steps& st = c.rules.steps;
	w.I32(st.ri); w.I32(st.lagE); w.I32(st.lagL); w.I32(st.reF); w.I32(st.FG);
	w.F32(c.rules.cell); w.F32(c.rules.redrawFraction); w.Bool(c.rules.restampOnCell);
	w.F32(c.rules.landedHeight); w.F32(c.rules.landedVision);
	w.I32(c.sensors); w.Bool(c.waterSeesSub); w.Bool(c.unfinished); w.Bool(c.ok);
	for (const float x : c.sensCell) w.F32(x);
	PutFlags(w, c.air); PutFlags(w, c.lua); PutFlags(w, c.cloak); PutFlags(w, c.onoff); PutFlags(w, c.full);
}
bool Get(Reader& r, Cfg& c) {
	Geometry& g = c.rules.geo;
	g.fe = r.F32(); g.ce = r.F32(); g.fnx = r.F32(); g.fnz = r.F32(); g.cnx = r.F32(); g.cnz = r.F32();
	g.FB = r.F32(); g.CB = r.F32(); g.VS = r.F32(); g.SS = r.F32(); g.MU = r.F32();
	Steps& st = c.rules.steps;
	st.ri = r.I32(); st.lagE = r.I32(); st.lagL = r.I32(); st.reF = r.I32(); st.FG = r.I32();
	c.rules.cell = r.F32(); c.rules.redrawFraction = r.F32(); c.rules.restampOnCell = r.Bool();
	c.rules.landedHeight = r.F32(); c.rules.landedVision = r.F32();
	c.sensors = r.I32(); c.waterSeesSub = r.Bool(); c.unfinished = r.Bool(); c.ok = r.Bool();
	for (float& x : c.sensCell) x = r.F32();
	return GetFlags(r, c.air) && GetFlags(r, c.lua) && GetFlags(r, c.cloak) && GetFlags(r, c.onoff) && GetFlags(r, c.full);
}

// ---- per id: a vector's size, then its entries that differ from a new one (by their bytes), ascending index ----

template <typename T>
std::string BytesOf(const T& x) {
	Writer w;
	Put(w, x);
	return w.Bytes();
}

template <typename T>
void PutSparse(Writer& w, const std::vector<T>& v) {
	const std::string plain = BytesOf(T{});
	std::vector<uint32_t> changed;
	for (size_t i = 0; i < v.size(); ++i)
		if (BytesOf(v[i]) != plain) changed.push_back(static_cast<uint32_t>(i));
	PutCount(w, v.size());
	PutCount(w, changed.size());
	for (const uint32_t i : changed) { w.U32(i); Put(w, v[i]); }
}

// each index must rise and be inside the size
template <typename T, typename... Old>
bool GetSparse(Reader& r, std::vector<T>& v, Old... old) {
	size_t size = 0, n = 0;
	if (!GetCount(r, size, 0) || !GetCount(r, n, ENTRY_BYTES) || n > size) return false;
	v.assign(size, T{});
	size_t next = 0;
	for (size_t k = 0; k < n; ++k) {
		const size_t i = r.U32();
		if (!r.Ok() || i < next || i >= size || !Get(r, v[i], old...)) return false;
		next = i + 1;
	}
	return r.Ok();
}

} // namespace

void SaveState(const State& s, Writer& w) {
	Put(w, s.cfg);
	PutSparse(w, s.units);
	PutCount(w, s.freshIds.size());
	for (const int u : s.freshIds) w.I32(u);
	PutSparse(w, s.srcs);
	PutSparse(w, s.waits);
	PutSparse(w, s.slots);
	w.Bool(s.lastShadow);
}

bool LoadState(State& s, Reader& r, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	const bool ownWaits = version == MIN_SAVE_VERSION;
	State got;
	if (!Get(r, got.cfg) || !GetSparse(r, got.units)) return false;
	size_t n = 0;
	if (!GetCount(r, n, ID_BYTES)) return false;
	got.freshIds.assign(n, 0);
	for (int& u : got.freshIds) u = r.I32();
	if (!GetSparse(r, got.srcs, ownWaits)) return false;
	if (ownWaits) got.waits.assign(got.units.size(), {});
	else if (!GetSparse(r, got.waits)) return false;
	if (!GetSparse(r, got.slots)) return false;
	got.lastShadow = r.Bool();
	if (!r.Ok()) return false;
	// per unit id both: Start sizes them alike and nothing resizes them
	if (got.srcs.size() != got.units.size() || got.waits.size() != got.units.size()) return false;
	// a unit's slot is -1 or one Slot made (slot 0 is never used)
	for (const Unit& u : got.units)
		if (u.slot != -1 && (u.slot < 1 || u.slot >= static_cast<int>(got.slots.size()))) return false;
	s = std::move(got);
	return true;
}

} // namespace KT1::IntelFactsCore
