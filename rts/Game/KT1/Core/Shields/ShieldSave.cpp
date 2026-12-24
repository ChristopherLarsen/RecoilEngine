/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core: see ShieldSave.h.

#include "Game/KT1/Core/Shields/ShieldSave.h"

namespace KT1::Core::Shields {

namespace {

using Registry::Reader;
using Registry::Writer;

void PutBlast(Writer& w, const Blast& b) {
	for (const float v : {b.x, b.y, b.z, b.r, b.amount}) w.F32(v);
	w.Str(b.dtype);
	w.I32(b.ally);
	w.I32(b.attacker);
	w.I32(b.step);
	Registry::PutCount(w, b.got.size());
	for (const auto& [u, v] : b.got) { w.I32(u); w.F32(v); }
	w.Bool(b.hasOutside);
	Registry::PutCount(w, b.outside.size());
	for (const auto& [u, v] : b.outside) { w.I32(u); w.Bool(v); }
}

bool GetBlast(Reader& r, Blast& b) {
	b = Blast{};
	for (float* v : {&b.x, &b.y, &b.z, &b.r, &b.amount}) *v = r.F32();
	b.dtype = r.Str();
	b.ally = r.I32();
	b.attacker = r.I32();
	b.step = r.I32();
	if (!Registry::GetIds(r, [&](int32_t u) { b.got.emplace_back(u, r.F32()); return u >= 0; })) return false;
	b.hasOutside = r.Bool();
	return Registry::GetIds(r, [&](int32_t u) { b.outside.emplace_back(u, r.Bool()); return u >= 0; }) && r.Ok();
}

} // namespace

void SaveShields(const ShieldState& state, const ShieldBook& book, Writer& w) {
	w.F32(state.values.decayOverride);
	Registry::PutCount(w, state.shields.size());
	for (const Shield& s : state.shields) {
		w.I32(s.unit);
		w.I32(s.def);
		w.F32(s.health);
		w.F32(s.frac);
		w.U8(static_cast<uint8_t>(s.reason));
		for (const bool v : {s.up, s.collapsed, s.wantOn, s.shortage, s.hasFrac}) w.Bool(v);
		for (const int32_t v : {s.upAt, s.regenAt, s.decaying, s.sentFlick, s.sentUp, s.sentStep, s.sentAt}) w.I32(v);
		Registry::PutCount(w, s.opened.size());
		for (const int32_t u : s.opened) w.I32(u);
	}
	Registry::PutMap(w, book.flying, [&w](const Flight& f) {
		for (const int32_t v : {f.weapon, f.ally, f.attacker}) w.I32(v);
		for (const float v : f.p) w.F32(v);
		w.Bool(f.stopped);
		Registry::PutMap(w, f.inside, [&w](bool in) { w.Bool(in); });
	});
	w.I32(book.blastSeq);
	Registry::PutCount(w, book.blasts.size());
	for (const auto& [k, b] : book.blasts) {
		w.U8(k.kind);
		for (const int32_t v : {k.a, k.b, k.c}) w.I32(v);
		PutBlast(w, b);
	}
	Registry::PutCount(w, book.byShooter.size());
	for (const auto& [k, b] : book.byShooter) {
		w.I32(k.first);
		w.I32(k.second);
		PutBlast(w, b);
	}
}

bool LoadShields(ShieldState& state, ShieldBook& book, int32_t maxUnits, Reader& r, uint32_t version) {
	state.shields.clear();
	book.flying.clear();
	book.blasts.clear();
	book.byShooter.clear();
	state.values.decayOverride = r.F32();
	const bool units = Registry::GetIds(r, [&](int32_t id) {
		Shield s;
		s.unit = id;
		s.def = r.I32();
		s.health = r.F32();
		s.frac = r.F32();
		const uint8_t reason = r.U8();
		for (bool* v : {&s.up, &s.collapsed, &s.wantOn, &s.shortage, &s.hasFrac}) *v = r.Bool();
		for (int32_t* v : {&s.upAt, &s.regenAt, &s.decaying, &s.sentFlick, &s.sentUp, &s.sentStep, &s.sentAt}) *v = r.I32();
		if (!r.Ok() || id < 0 || id >= maxUnits || !Registry::InRange(s.def, state.hasDef.size()) || !state.hasDef[s.def]) return false;
		if (reason > static_cast<uint8_t>(Reason::Building)) return false;
		s.reason = static_cast<Reason>(reason);
		if (version >= 2 && !Registry::GetIds(r, [&](int32_t u) { s.opened.push_back(u); return u >= 0 && u < maxUnits; })) return false;
		state.shields.push_back(s);
		return true;
	});
	if (!units) return false;
	const bool flights = Registry::GetMap(r, book.flying, [&](int32_t id, Flight& f) {
		for (int32_t* v : {&f.weapon, &f.ally, &f.attacker}) *v = r.I32();
		for (float& v : f.p) v = r.F32();
		f.stopped = r.Bool();
		return id >= 0 && Registry::GetMap(r, f.inside, [&](int32_t, bool& in) { in = r.Bool(); return true; });
	});
	if (!flights) return false;
	book.blastSeq = r.I32();
	size_t n = 0;
	if (!Registry::GetCount(r, n)) return false;
	for (size_t i = 0; i < n; ++i) {
		BlastKey k;
		const uint8_t kind = r.U8();
		if (kind > BlastKey::Exploded) return false;
		k.kind = static_cast<BlastKey::Kind>(kind);
		for (int32_t* v : {&k.a, &k.b, &k.c}) *v = r.I32();
		if (!GetBlast(r, book.blasts[k])) return false;
	}
	if (book.blasts.size() != n || !Registry::GetCount(r, n)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t weapon = r.I32(), attacker = r.I32();
		if (!GetBlast(r, book.byShooter[{weapon, attacker}])) return false;
	}
	return book.byShooter.size() == n && r.Ok();
}

} // namespace KT1::Core::Shields
