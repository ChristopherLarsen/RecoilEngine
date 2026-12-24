/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: what a saved game keeps of system AMove (AMoveSave.h). No engine include.

#include "AMoveSave.h"

#include <cstring>

namespace KT1::Core::AMove {

namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t MOST = 1u << 22;     // DESIGN: far above any list AMove keeps (points, boxes, events)
constexpr size_t ID_BYTES = 4;        // DESIGN: an I32 or U32
constexpr size_t TASK_BYTES = 106;     // DESIGN: the least one task takes as written below (empty route)
constexpr size_t POINT_BYTES = 8;     // DESIGN: Point as written below
constexpr size_t BOX_BYTES = 16;      // DESIGN: LegBox as written below
constexpr size_t ATTACKER_BYTES = 8;  // DESIGN: Attacker as written below
constexpr size_t STARTED_BYTES = 12;  // DESIGN: Started as written below
constexpr size_t EVENT_BYTES = 5;     // DESIGN: Event as written below
constexpr size_t ARMY_BYTES = 9;      // DESIGN: the least one SeenCache army takes as written below
constexpr size_t CELL_BYTES = 12;     // DESIGN: a (cell key, unit) pair as written below

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
bool GetCount(Reader& r, size_t& n, size_t most, size_t each) {
	n = r.U32();
	return r.Ok() && n <= most && r.Fits(n, each);
}

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool InUnits(int32_t id, size_t maxUnits) { return id >= 0 && static_cast<size_t>(id) < maxUnits; }
bool UnitOrNone(int32_t id, size_t maxUnits) { return id == Orders::NO_UNIT || InUnits(id, maxUnits); }

void Put(Writer& w, const Headway& h) { w.Bool(h.set); w.F32(h.best); w.I32(h.at); }
void Get(Reader& r, Headway& h) { h.set = r.Bool(); h.best = r.F32(); h.at = r.I32(); }

void Put(Writer& w, const Route& route) {
	PutCount(w, route.points.size());
	for (const Point& p : route.points) { w.F32(p.x); w.F32(p.z); }
	w.I32(route.leg);
	PutCount(w, route.boxes.size());
	for (const LegBox& b : route.boxes) { w.F32(b.minX); w.F32(b.maxX); w.F32(b.minZ); w.F32(b.maxZ); }
	w.F32(route.boxRadius);
}
bool Get(Reader& r, Route& route) {
	size_t n = 0;
	if (!GetCount(r, n, MOST, POINT_BYTES)) return false;
	route.points.assign(n, {});
	for (Point& p : route.points) { p.x = r.F32(); p.z = r.F32(); }
	route.leg = r.I32();
	// a built route has a leg after `leg`; a task's route is built at its start, but an empty one is kept as it was
	if (!r.Ok() || route.leg < 0 || (n > 0 && static_cast<size_t>(route.leg) + 1 >= n) || (n == 0 && route.leg != 0)) return false;
	if (!GetCount(r, n, MOST, BOX_BYTES)) return false;
	route.boxes.assign(n, {});
	for (LegBox& b : route.boxes) { b.minX = r.F32(); b.maxX = r.F32(); b.minZ = r.F32(); b.maxZ = r.F32(); }
	route.boxRadius = r.F32();
	return r.Ok();
}

// every column of one slot, in the order State declares them
void PutTask(Writer& w, const State& s, DenseIndex::Slot i) {
	w.U8(s.mode[i]);
	w.F32(s.goal[i].x); w.F32(s.goal[i].y); w.F32(s.goal[i].z);
	w.U32(s.tag[i]); w.I32(s.target[i]);
	w.Bool(s.resume[i].set); w.F32(s.resume[i].x); w.F32(s.resume[i].z); w.F32(s.resume[i].y);
	w.Bool(s.chase[i].set); w.F32(s.chase[i].x); w.F32(s.chase[i].z); w.F32(s.chase[i].y);
	w.I32(s.due[i]); w.I32(s.pickDue[i]); w.U8(s.flags[i]); w.F32(s.uncappedSpeed[i]);
	Put(w, s.back[i]); Put(w, s.arrival[i]);
	Put(w, s.route[i]);
	PutCount(w, s.picked[i].size());
	for (const int32_t id : s.picked[i]) w.I32(id);
}
bool GetTask(Reader& r, State& s, DenseIndex::Slot i, size_t maxUnits) {
	s.mode[i] = r.U8();
	if (s.mode[i] > static_cast<uint8_t>(Mode::Back)) return false;
	s.goal[i].x = r.F32(); s.goal[i].y = r.F32(); s.goal[i].z = r.F32();
	s.tag[i] = r.U32(); s.target[i] = r.I32();
	if (!r.Ok() || !UnitOrNone(s.target[i], maxUnits)) return false;
	s.resume[i].set = r.Bool(); s.resume[i].x = r.F32(); s.resume[i].z = r.F32(); s.resume[i].y = r.F32();
	s.chase[i].set = r.Bool(); s.chase[i].x = r.F32(); s.chase[i].z = r.F32(); s.chase[i].y = r.F32();
	s.due[i] = r.I32(); s.pickDue[i] = r.I32(); s.flags[i] = r.U8(); s.uncappedSpeed[i] = r.F32();
	Get(r, s.back[i]); Get(r, s.arrival[i]);
	if (!Get(r, s.route[i])) return false;
	size_t n = 0;
	if (!GetCount(r, n, MOST, ID_BYTES)) return false;
	std::vector<int32_t>& picked = s.picked[i];
	picked.assign(n, 0);
	for (size_t k = 0; k < n; ++k) {
		picked[k] = r.I32();
		if (!r.Ok() || picked[k] < 0 || (k > 0 && picked[k] <= picked[k - 1])) return false;   // ascending, unique
	}
	return r.Ok();
}

void Put(Writer& w, const SortedIdList& list) {
	PutCount(w, static_cast<size_t>(list.Size()));
	for (const SortedIdList::Id id : list) w.I32(id);
}
bool Get(Reader& r, SortedIdList& list, size_t maxUnits) {
	size_t n = 0;
	if (!GetCount(r, n, maxUnits, ID_BYTES)) return false;
	list.Clear();
	int32_t last = Orders::NO_UNIT;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !InUnits(id, maxUnits) || id <= last || !list.Insert(id)) return false;   // ascending, unique
		last = id;
	}
	return true;
}

bool Before(const Attacker& a, const Attacker& b) { return a.target != b.target ? a.target < b.target : a.unit < b.unit; }

} // namespace

// ---- SeenCache ------------------------------------------------------------------------------------------------------

void SeenCache::Save(Writer& w) const {
	PutCount(w, armies.size());
	w.F32(cell);
	w.I32(builtAt);
	for (const Army& a : armies) {
		w.Bool(a.built);
		PutCount(w, a.all.size());
		for (const Orders::UnitId u : a.all) w.I32(u);
		PutCount(w, a.cells.size());
		for (const auto& [key, unit] : a.cells) { w.I64(key); w.I32(unit); }
	}
}

bool SeenCache::Load(Reader& r, int32_t maxUnits) {
	const size_t units = static_cast<size_t>(maxUnits < 0 ? 0 : maxUnits);
	size_t n = 0;
	if (!GetCount(r, n, MOST, ARMY_BYTES) || n != armies.size()) return false;   // another number of armies
	const float c = r.F32();
	builtAt = r.I32();
	if (!r.Ok() || !SameBits(c, cell)) return false;   // another cell size
	for (Army& a : armies) {
		a.built = r.Bool();
		if (!GetCount(r, n, units, ID_BYTES)) return false;
		a.all.assign(n, Orders::NO_UNIT);
		for (Orders::UnitId& u : a.all) {
			u = r.I32();
			if (!r.Ok() || !InUnits(u, units)) return false;
		}
		if (!GetCount(r, n, units, CELL_BYTES) || n != a.all.size()) return false;   // one cell entry per unit seen
		a.cells.assign(n, {});
		for (size_t k = 0; k < n; ++k) {
			a.cells[k].first = r.I64();
			a.cells[k].second = r.I32();
			if (!r.Ok() || !InUnits(a.cells[k].second, units) || (k > 0 && !(a.cells[k - 1] < a.cells[k]))) return false;
		}
		if (!a.built && !a.all.empty()) return false;   // an army not built holds nothing
	}
	return true;
}

// ---- State ----------------------------------------------------------------------------------------------------------

void SaveState(const State& s, Writer& w) {
	const DenseIndex& index = s.units.index;
	PutCount(w, static_cast<size_t>(index.Capacity()));
	PutCount(w, static_cast<size_t>(index.Size()));
	for (DenseIndex::Slot i = 0; i < index.Size(); ++i) {   // slot order: a load gives each unit its old slot
		w.I32(index.IdOf(i));
		PutTask(w, s, i);
	}
	w.I32(s.wheel.Now());
	Put(w, s.changed);
	Put(w, s.stepping);
	s.seen.Save(w);
	PutCount(w, s.attackers.size());
	for (const Attacker& a : s.attackers) { w.I32(a.target); w.I32(a.unit); }
	PutCount(w, s.started.size());
	for (const Started& st : s.started) { w.U64(st.group); w.I32(st.unit); }
	PutCount(w, s.events.size());
	for (const Event& e : s.events) { w.I32(e.unit); w.U8(static_cast<uint8_t>(e.kind)); }
}

bool LoadState(State& s, Reader& r) {
	DenseIndex& index = s.units.index;
	const size_t maxUnits = static_cast<size_t>(index.Capacity());
	// another unit limit, or not a fresh Init
	if (r.U32() != maxUnits || !r.Ok() || index.Size() != 0 || !s.attackers.empty() || s.changed.Size() != 0) return false;
	size_t n = 0;
	if (!GetCount(r, n, maxUnits, TASK_BYTES)) return false;
	for (size_t k = 0; k < n; ++k) {
		const int32_t id = r.I32();
		const DenseIndex::Slot slot = r.Ok() ? s.units.AddUnit(id) : DenseIndex::NONE;
		// out of range (NONE) or repeated (its first slot): refused
		if (slot != static_cast<DenseIndex::Slot>(k) || !GetTask(r, s, slot, maxUnits)) return false;
	}
	const Step last = r.I32();
	if (!r.Ok() || last < -1) return false;   // DESIGN: -1, the wheel's Init step before its first Take
	s.RebuildWheel(last);
	if (!Get(r, s.changed, maxUnits) || !Get(r, s.stepping, maxUnits)) return false;
	if (!s.seen.Load(r, static_cast<int32_t>(maxUnits))) return false;
	if (!GetCount(r, n, maxUnits, ATTACKER_BYTES)) return false;
	s.attackers.assign(n, {});
	for (size_t k = 0; k < n; ++k) {
		Attacker& a = s.attackers[k];
		a.target = r.I32(); a.unit = r.I32();
		if (!r.Ok() || !InUnits(a.target, maxUnits) || s.SlotOf(a.unit) == DenseIndex::NONE) return false;
		if (k > 0 && !Before(s.attackers[k - 1], a)) return false;   // ascending (target, unit), unique
	}
	if (!GetCount(r, n, MOST, STARTED_BYTES)) return false;
	s.started.assign(n, {});
	for (Started& st : s.started) {
		st.group = r.U64(); st.unit = r.I32();
		if (!r.Ok() || !InUnits(st.unit, maxUnits)) return false;
	}
	if (!GetCount(r, n, MOST, EVENT_BYTES)) return false;
	s.events.assign(n, {});
	for (Event& e : s.events) {
		e.unit = r.I32();
		const uint8_t kind = r.U8();
		if (!r.Ok() || !InUnits(e.unit, maxUnits) || kind > static_cast<uint8_t>(EventKind::BuilderStep)) return false;
		e.kind = static_cast<EventKind>(kind);
	}
	return r.Ok();
}

} // namespace KT1::Core::AMove
