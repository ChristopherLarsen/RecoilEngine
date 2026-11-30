/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/Placement/PlacementSave.h"

#include <cmath>

namespace KT1::Core::Placement {
namespace {

using Registry::Reader;
using Registry::Writer;

void Put(Writer& w, int value) { w.I32(value); }
bool Get(Reader& r, int& value) { value = r.I32(); return r.Ok(); }

void Put(Writer& w, const std::string& value) { w.Str(value); }
bool Get(Reader& r, std::string& value) { value = r.Str(); return r.Ok(); }

bool GetBool(Reader& r, bool& value) {
	const uint8_t byte = r.U8();
	value = byte != 0;
	return r.Ok() && byte <= 1;   // DESIGN: Writer::Bool writes exactly 0 or 1
}

bool FinitePoint(float x, float z) { return std::isfinite(x) && std::isfinite(z); }

void Put(Writer& w, const Rect& a) {
	w.F32(a.x1); w.F32(a.z1); w.F32(a.x2); w.F32(a.z2);
}
bool Get(Reader& r, Rect& a) {
	a = {r.F32(), r.F32(), r.F32(), r.F32()};
	return r.Ok() && FinitePoint(a.x1, a.z1) && FinitePoint(a.x2, a.z2) && a.x1 < a.x2 && a.z1 < a.z2;
}

void Put(Writer& w, const Deposit& d) {
	w.F32(d.x); w.F32(d.z); w.I32(d.nx); w.I32(d.nz);
}
bool Get(Reader& r, Deposit& d) {
	d = {r.F32(), r.F32(), r.I32(), r.I32()};
	return r.Ok() && FinitePoint(d.x, d.z);
}

void Put(Writer& w, const Site& s) {
	w.I32(s.def); w.F32(s.x); w.F32(s.z); w.I32(s.facing); w.U32(s.tag); w.Bool(s.refused); w.I32(s.building);
}
bool Get(Reader& r, Site& s) {
	s.def = r.I32(); s.x = r.F32(); s.z = r.F32(); s.facing = r.I32(); s.tag = r.U32();
	return FinitePoint(s.x, s.z) && GetBool(r, s.refused) && Get(r, s.building);
}

void Put(Writer& w, const ClearSite& s) {
	w.I32(s.builder); w.I32(s.team); w.I32(s.def); w.F32(s.x); w.F32(s.z); w.I32(s.facing);
}
bool Get(Reader& r, ClearSite& s) {
	s = {r.I32(), r.I32(), r.I32(), r.F32(), r.F32(), r.I32()};
	return r.Ok() && FinitePoint(s.x, s.z);
}

void Put(Writer& w, const Blocking& b) {
	w.Bool(b.blocking); w.Bool(b.solid); w.Bool(b.projectiles); w.Bool(b.rays);
	w.Bool(b.crushable); w.Bool(b.enemyPush); w.Bool(b.heights);
}
bool Get(Reader& r, Blocking& b) {
	return GetBool(r, b.blocking) && GetBool(r, b.solid) && GetBool(r, b.projectiles) && GetBool(r, b.rays) &&
		GetBool(r, b.crushable) && GetBool(r, b.enemyPush) && GetBool(r, b.heights);
}
void Put(Writer& w, const std::pair<int, Blocking>& entry) {
	w.I32(entry.first); Put(w, entry.second);
}
bool Get(Reader& r, std::pair<int, Blocking>& entry) {
	return Get(r, entry.first) && Get(r, entry.second);
}

void Put(Writer& w, const ListRecord& a) {
	w.U8(a.kind); w.I32(a.team); w.I32(a.unit); w.I32(a.def); w.I32(a.builder); w.I32(a.frame);
	w.F32(a.x); w.F32(a.z); w.Str(a.text);
}
bool Get(Reader& r, ListRecord& a) {
	a.kind = static_cast<char>(r.U8());
	a.team = r.I32(); a.unit = r.I32(); a.def = r.I32(); a.builder = r.I32(); a.frame = r.I32();
	a.x = r.F32(); a.z = r.F32(); a.text = r.Str();
	return r.Ok() && FinitePoint(a.x, a.z) && (a.kind == 'r' || a.kind == 'm' || a.kind == 'c' || a.kind == 'p');
}

template<typename Range>
void PutRange(Writer& w, const Range& values) {
	w.U32(static_cast<uint32_t>(values.size()));
	for (const auto& value : values) Put(w, value);
}

bool ReadCount(Reader& r, uint32_t& count) {
	count = r.U32();
	return r.Ok() && r.Fits(count, 1);   // DESIGN: every element uses at least one byte
}

template<typename T>
bool GetVector(Reader& r, std::vector<T>& values) {
	uint32_t count;
	if (!ReadCount(r, count)) return false;
	for (uint32_t i = 0; i < count; ++i) {
		T value{};
		if (!Get(r, value)) return false;
		values.push_back(std::move(value));
	}
	return true;
}

void Put(Writer& w, const LetThrough& a) {
	Put(w, a.site); PutRange(w, a.units); Put(w, a.state);
}
bool Get(Reader& r, LetThrough& a) {
	return Get(r, a.site) && GetVector(r, a.units) && Get(r, a.state);
}

void Put(Writer& w, const PassStart& p) {
	w.I32(p.def); w.F32(p.x); w.F32(p.z); Put(w, p.site); PutRange(w, p.units);
}
bool Get(Reader& r, PassStart& p) {
	p.def = r.I32(); p.x = r.F32(); p.z = r.F32();
	return FinitePoint(p.x, p.z) && Get(r, p.site) && GetVector(r, p.units);
}

void Put(Writer& w, const std::set<int>& ids) { PutRange(w, ids); }
bool Get(Reader& r, std::set<int>& ids) {
	uint32_t count;
	if (!ReadCount(r, count)) return false;
	for (uint32_t i = 0; i < count; ++i) {
		const int id = r.I32();
		if (!r.Ok() || !ids.insert(id).second) return false;
	}
	return true;
}

template<typename T>
void Put(Writer& w, const std::optional<T>& item) {
	w.Bool(item.has_value());
	if (item) Put(w, *item);
}

template<typename T>
bool Get(Reader& r, std::optional<T>& item) {
	bool present;
	if (!GetBool(r, present)) return false;
	return !present || Get(r, item.emplace());
}

template<typename T>
void PutMap(Writer& w, const std::map<int, T>& values) {
	w.U32(static_cast<uint32_t>(values.size()));
	for (const auto& [id, value] : values) { w.I32(id); Put(w, value); }
}

template<typename T>
bool GetMap(Reader& r, std::map<int, T>& values) {
	uint32_t count;
	if (!ReadCount(r, count)) return false;
	for (uint32_t i = 0; i < count; ++i) {
		const int id = r.I32();
		T value{};
		if (!Get(r, value) || !values.emplace(id, std::move(value)).second) return false;
	}
	return true;
}

bool ValidDefinitions(const State& s, const std::function<bool(int)>& isStructure) {
	for (const auto& entry : s.watched) {
		const auto& site = entry.second;
		if (site && !isStructure(site->def)) return false;
	}
	for (const ClearSite& site : s.clearNext) {
		if (!isStructure(site.def)) return false;
	}
	return !s.passStart || isStructure(s.passStart->def);
}

} // namespace

void Save(const State& s, Writer& w) {
	w.I32(s.lastOccupant); w.F32(s.pointCell); w.Bool(s.havePoints);
	PutRange(w, s.points);
	PutMap(w, s.ordered);
	PutMap(w, s.watched);
	PutRange(w, s.clearNext);
	PutRange(w, s.passing);
	PutMap(w, s.letThrough);
	Put(w, s.passStart);
	PutMap(w, s.createdBy);
	PutMap(w, s.waiting);
	PutRange(w, s.records);
	w.Bool(s.paysFeatureEnergy); w.Bool(s.propsHanded);
	w.I32(s.propFixed); w.I32(s.propEnergyOnly);
}

bool Load(State& state, Reader& r, const std::function<bool(int)>& isStructure) {
	State s;
	s.lastOccupant = r.I32();
	s.pointCell = r.F32();
	if (!std::isfinite(s.pointCell) || s.pointCell <= 0 || !GetBool(r, s.havePoints) ||
		!GetVector(r, s.points) || !GetMap(r, s.ordered) || !GetMap(r, s.watched) || !GetVector(r, s.clearNext) || !GetVector(r, s.passing) ||
		!GetMap(r, s.letThrough) || !Get(r, s.passStart) || !GetMap(r, s.createdBy) ||
		!GetMap(r, s.waiting) || !GetVector(r, s.records) || !GetBool(r, s.paysFeatureEnergy) ||
		!GetBool(r, s.propsHanded) || !Get(r, s.propFixed) || !Get(r, s.propEnergyOnly) ||
		!r.AtEnd() || !ValidDefinitions(s, isStructure))
		return false;
	state = std::move(s);
	return true;
}

} // namespace KT1::Core::Placement
