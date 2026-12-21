/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the state of rule Intel and its part of a saved game (IntelDetectState.h). Standard library only.

#include "IntelDetectState.h"

#include <utility>

namespace KT1::Core::IntelDetect {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 16;   // DESIGN: above the engine's unit limit (32000), so above any unit, def or group count
// DESIGN: the bytes Save writes per def, per changed unit record (index, seen, ally, cloak, fake; v6 two more numbers, and one per def), per changed pair state
// (index, now, also, set, frame, v5 channels), per group member, and the fewest per army (id, group count, state size, changed count)
constexpr size_t DEF_BYTES_V5 = 7, REC_BYTES_V5 = 11, ST_BYTES_V4 = 11, MEMBER_BYTES = 4, ARMY_BYTES = 16;

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
bool GetCount(Reader& r, size_t& n, size_t each) {
	n = r.U32();
	return r.Ok() && n <= MOST && r.Fits(n, each);
}

bool Plain(const UnitRec& u) { return !u.seen && u.ally == -1 && !u.cloak && !u.fake && u.stealth.Plain(); }
bool Plain(const St& s) { return s.now == ST_NONE && !s.also && !s.set && s.frame == -1 && s.channels == 0; }

// a vector's size, then its entries that differ from a new one, ascending index
template <typename T, typename Put>
void PutSparse(Writer& w, const std::vector<T>& v, Put put) {
	PutCount(w, v.size());
	size_t n = 0;
	for (const T& x : v) n += Plain(x) ? 0 : 1;
	PutCount(w, n);
	for (size_t i = 0; i < v.size(); ++i)
		if (!Plain(v[i])) { w.U32(static_cast<uint32_t>(i)); put(v[i]); }
}

// the index of each entry must rise and be inside the size; an entry written that is a new one's is refused (Save never writes it)
template <typename T, typename Get>
bool GetSparse(Reader& r, std::vector<T>& v, size_t each, Get get) {
	size_t size = 0, n = 0;
	if (!GetCount(r, size, 0) || !GetCount(r, n, each) || n > size) return false;
	v.assign(size, T{});
	size_t next = 0;
	for (size_t k = 0; k < n; ++k) {
		const size_t i = r.U32();
		if (!r.Ok() || i < next || i >= size) return false;
		get(v[i]);
		if (!r.Ok() || Plain(v[i])) return false;
		next = i + 1;
	}
	return r.Ok();
}

} // namespace

void Save(const State& s, Writer& w) {
	w.Bool(s.rules.exact); w.Bool(s.rules.waterSeesSub); w.Bool(s.rules.sonarShips); w.Bool(s.rules.losVerify);
	w.F32(s.rules.cell); w.I32(s.rules.rate);
	w.Bool(s.turns); w.I32(s.turn);
	PutCount(w, s.defs.size());
	for (const Def& d : s.defs) { w.Bool(d.floater); w.Bool(d.jam); w.Bool(d.canMove); w.Bool(d.hover); w.Bool(d.layered); w.Bool(d.radarStealth); w.Bool(d.sonarStealth); w.I32(d.reactSteps); }
	PutSparse(w, s.recs, [&](const UnitRec& u) { w.Bool(u.seen); w.I32(u.ally); w.Bool(u.cloak); w.Bool(u.fake); w.I32(u.stealth.prevOn); w.I32(u.stealth.holdUntil); });
	PutCount(w, s.armies.size());
	for (const auto& [a, ar] : s.armies) {
		w.I32(a);
		PutCount(w, ar.group.size());
		for (const int g : ar.group) w.I32(g);
		PutSparse(w, ar.st, [&](const St& x) { w.U8(x.now); w.Bool(x.also); w.Bool(x.set); w.I32(x.frame); w.U8(x.channels); });
	}
}

bool Load(State& s, Reader& r, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	const bool hasChannels = version > MIN_SAVE_VERSION;   // v4: learn the channels on the next visit, never guess a trail
	const bool hasStealthWait = version >= 6;              // DESIGN: an older save keeps stealth without the wait
	State got;
	got.rules.exact = r.Bool(); got.rules.waterSeesSub = r.Bool(); got.rules.sonarShips = r.Bool(); got.rules.losVerify = r.Bool();
	got.rules.cell = r.F32(); got.rules.rate = r.I32();
	got.turns = r.Bool(); got.turn = r.I32();
	size_t n = 0;
	if (!GetCount(r, n, DEF_BYTES_V5 + (hasStealthWait ? 4 : 0))) return false;
	got.defs.assign(n, Def{});
	for (Def& d : got.defs) { d.floater = r.Bool(); d.jam = r.Bool(); d.canMove = r.Bool(); d.hover = r.Bool(); d.layered = r.Bool(); d.radarStealth = r.Bool(); d.sonarStealth = r.Bool(); if (hasStealthWait) d.reactSteps = r.I32(); }
	if (!GetSparse(r, got.recs, REC_BYTES_V5 + (hasStealthWait ? 8 : 0),
	               [&](UnitRec& u) { u.seen = r.Bool(); u.ally = r.I32(); u.cloak = r.Bool(); u.fake = r.Bool();
	                   if (hasStealthWait) { u.stealth.prevOn = r.I32(); u.stealth.holdUntil = r.I32(); } }))
		return false;
	if (!GetCount(r, n, ARMY_BYTES)) return false;
	for (size_t k = 0; k < n; ++k) {
		const auto [at, isNew] = got.armies.try_emplace(r.I32());
		if (!r.Ok() || !isNew) return false;
		Army& ar = at->second;
		size_t ng = 0;
		if (!GetCount(r, ng, MEMBER_BYTES)) return false;
		ar.group.assign(ng, 0);
		for (int& g : ar.group) g = r.I32();
		const bool ok = GetSparse(r, ar.st, ST_BYTES_V4 + (hasChannels ? 1 : 0), [&](St& x) {
			x.now = r.U8(); x.also = r.Bool(); x.set = r.Bool(); x.frame = r.I32();
			if (hasChannels) x.channels = r.U8();
		});
		if (!ok) return false;
		for (const St& x : ar.st)
			if (x.now > ST_SEEN || (x.channels & ~CHANNELS) != 0 || (x.channels != 0 && (!x.set || x.now == ST_NONE))) return false;
	}
	if (!r.Ok()) return false;
	s = std::move(got);
	return true;
}

} // namespace KT1::Core::IntelDetect
