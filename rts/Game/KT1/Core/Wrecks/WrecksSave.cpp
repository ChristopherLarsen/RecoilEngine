/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the saved-game chunk (WrecksSave.h). No engine include.

#include "WrecksSave.h"

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Wrecks {

using Registry::GetCount;
using Registry::GetIds;
using Registry::GetOptional;
using Registry::InRange;
using Registry::PutCount;
using Registry::PutOptional;
using Registry::PutSparse;
using Registry::Reader;
using Registry::Writer;

namespace {

constexpr int FURTHEST = 1 << 24;   // DESIGN: steps from the save a wreck may be due, so a step's arithmetic cannot overflow

void Put(Writer& w, const Values& v) {
	w.Bool(v.eco);
	w.F32(v.massFactor); w.F32(v.energyFactor); w.F32(v.healthFactor); w.F32(v.overkillLimit); w.F32(v.minBuilt); w.F32(v.delay);
	PutOptional(w, v.waterFactor);
	PutCount(w, v.tierFactor.size());
	for (const float f : v.tierFactor) w.F32(f);
	PutOptional(w, v.landDeathDelay); PutOptional(w, v.deathDelay); PutOptional(w, v.deathTicks); PutOptional(w, v.shipDelay);
}

bool Get(Reader& r, Values& v) {
	v = {};
	v.eco = r.Bool();
	v.massFactor = r.F32(); v.energyFactor = r.F32(); v.healthFactor = r.F32(); v.overkillLimit = r.F32(); v.minBuilt = r.F32();
	v.delay = r.F32();
	v.waterFactor = GetOptional(r);
	size_t n = 0;
	if (!GetCount(r, n)) return false;
	v.tierFactor.assign(n, 0);
	for (float& f : v.tierFactor) f = r.F32();
	v.landDeathDelay = GetOptional(r); v.deathDelay = GetOptional(r); v.deathTicks = GetOptional(r); v.shipDelay = GetOptional(r);
	return r.Ok();
}

void Put(Writer& w, const Wreck& x) {
	w.F32(x.dryMetal); w.F32(x.dryEnergy); w.F32(x.health); w.F32(x.metal); w.F32(x.energy); w.F32(x.x); w.F32(x.z);
	w.F32(x.overkill); w.Bool(x.water); w.I32(x.heading); w.I32(x.def); w.I32(x.unit); w.I32(x.at);
	w.F32(x.y); w.Bool(x.keepY);
}

bool Get(Reader& r, Wreck& x, size_t units, size_t defs) {
	x.dryMetal = r.F32(); x.dryEnergy = r.F32(); x.health = r.F32(); x.metal = r.F32(); x.energy = r.F32(); x.x = r.F32();
	x.z = r.F32(); x.overkill = r.F32(); x.water = r.Bool(); x.heading = r.I32(); x.def = r.I32(); x.unit = r.I32();
	x.at = r.I32();
	x.y = r.F32(); x.keepY = r.Bool();
	return r.Ok() && InRange(x.unit, units) && InRange(x.def, defs);
}

void PutFlags(Writer& w, const std::vector<uint8_t>& flags) {
	PutSparse(w, flags, [](uint8_t f) { return f != 0; }, [](uint8_t) {});
}

bool GetFlags(Reader& r, std::vector<uint8_t>& flags, int limit) {
	flags.clear();
	return GetIds(r, [&](int id) {
		if (!InRange(id, static_cast<size_t>(limit))) return false;
		flags.resize(static_cast<size_t>(id) + 1, 0);
		flags[id] = 1;
		return true;
	});
}

} // namespace

void SaveAccess::Save(const Book& s, Writer& w) {
	w.Bool(s.stage != Book::Stage::Done);   // inside a pass: refused at load
	PutCount(w, s.defs.size());
	w.Bool(s.settings.rateFix);
	w.F32(s.settings.damageScale);
	Put(w, s.values);
	PutSparse(w, s.hits, [](const Hit& h) { return h.set; }, [&w](const Hit& h) { w.F32(h.before); w.F32(h.damage); });
	PutCount(w, s.held.size());
	for (const auto& [unit, wreck] : s.held) { w.I32(unit); Put(w, wreck); }
	PutCount(w, s.pending.size());
	for (const auto& [seq, wreck] : s.pending) { w.I32(seq); Put(w, wreck); }
	w.I32(s.serial);
	w.I32(s.wheel.Now());
	PutFlags(w, s.ours);
	PutFlags(w, s.noWreck);
	PutFlags(w, s.noOverkill);
	PutSparse(w, s.made, [](const Book::MadeRecord& m) { return m.kind != Made::Unknown; },
		[&w](const Book::MadeRecord& m) { w.U8(static_cast<uint8_t>(m.kind)); w.I32(m.feature); });
	PutCount(w, s.posed.size());
	for (const Book::Lying& l : s.posed) { w.I32(l.feature); w.I32(l.born); w.Bool(l.young); }
	w.I32(s.placeSerial);   // port 02-041: the cap's tie-break
	PutSparse(w, s.placedAt, [](int32_t n) { return n != 0; }, [&w](int32_t n) { w.I32(n); });
	w.I32(s.passFrame);
	w.Bool(s.begun);
}

bool SaveAccess::Load(Book& s, int maxUnits, int maxFeatures, int frame, Reader& r) {
	const size_t units = static_cast<size_t>(maxUnits);
	const size_t defs = s.defs.size();
	if (r.Bool() || s.stage != Book::Stage::Done || !s.pending.empty()) return false;
	if (r.U32() != defs || !r.Ok()) return false;
	s.settings.rateFix = r.Bool();
	s.settings.damageScale = r.F32();
	if (!Get(r, s.values)) return false;
	s.hits.clear();
	if (!GetIds(r, [&](int unit) {
			if (!InRange(unit, units)) return false;
			s.hits.resize(static_cast<size_t>(unit) + 1);
			Hit& h = s.hits[unit];
			h.set = true; h.before = r.F32(); h.damage = r.F32();
			return r.Ok();
		})) return false;
	s.held.clear();
	if (!GetIds(r, [&](int unit) {
			Wreck x;
			if (!InRange(unit, units) || !Get(r, x, units, defs)) return false;
			s.held.emplace_back(unit, x);
			return true;
		})) return false;
	if (!GetIds(r, [&](int32_t seq) {
			Wreck x;
			if (seq < 1 || !Get(r, x, units, defs)) return false;
			if (x.at < frame - FURTHEST || x.at > frame + FURTHEST) return false;
			s.pending.emplace_back(seq, x);
			return true;
		})) return false;
	s.serial = r.I32();
	if (s.serial < 0 || (!s.pending.empty() && s.pending.back().first > s.serial)) return false;
	const int32_t now = r.I32();
	if (!r.Ok() || now < frame - FURTHEST || now > frame) return false;
	s.StartWheel(now);
	for (const auto& [seq, wreck] : s.pending) s.wheel.Schedule(seq, wreck.at);
	if (!GetFlags(r, s.ours, maxFeatures) || !GetFlags(r, s.noWreck, maxUnits) || !GetFlags(r, s.noOverkill, maxUnits))
		return false;
	s.made.clear();
	if (!GetIds(r, [&](int unit) {
			const uint8_t kind = r.U8();
			if (!InRange(unit, units) || kind > static_cast<uint8_t>(Made::Placed)) return false;
			s.made.resize(static_cast<size_t>(unit) + 1);
			s.made[unit].kind = static_cast<Made>(kind);
			s.made[unit].feature = r.I32();
			return r.Ok();
		})) return false;
	s.posed.clear();
	if (!GetIds(r, [&](int feature) {
			Book::Lying l{};
			l.feature = feature; l.born = r.I32(); l.young = r.Bool();
			s.posed.push_back(l);
			return r.Ok() && InRange(feature, static_cast<size_t>(maxFeatures));
		})) return false;
	s.placeSerial = r.I32();
	if (!r.Ok() || s.placeSerial < 0) return false;
	s.placedAt.clear();
	if (!GetIds(r, [&](int feature) {
			if (!InRange(feature, static_cast<size_t>(maxFeatures))) return false;
			const int32_t n = r.I32();
			if (n < 1 || n > s.placeSerial) return false;
			s.placedAt.resize(static_cast<size_t>(feature) + 1, 0);
			s.placedAt[feature] = n;
			return r.Ok();
		})) return false;
	s.passFrame = r.I32();
	s.begun = r.Bool();
	return r.Ok() && s.passFrame >= 0;
}

} // namespace KT1::Core::Wrecks
