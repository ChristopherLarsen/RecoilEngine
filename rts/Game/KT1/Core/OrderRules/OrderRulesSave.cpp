/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core: its saved state (OrderRulesSave.h). No engine include.

#include "OrderRulesSave.h"

#include <algorithm>

namespace KT1::Core::OrderRules {

using Registry::Reader;
using Registry::Writer;

namespace {

constexpr size_t UNIT_BYTES = 4 + 8 + (1 + 4 + 4) + (1 + 4) + (1 + 4 + 4) + (1 + 4 + 4 + 4);   // DESIGN: one unit's record as Save writes it
constexpr size_t ID_BYTES = 4;      // DESIGN: one list id
constexpr size_t FLOAT_BYTES = 4;   // DESIGN: one float

bool GetBool(Reader& r, bool& out) {
	const uint8_t b = r.U8();
	out = b == 1;
	return r.Ok() && b <= 1;
}

bool Held(const std::vector<char>& held, int32_t id) {
	return id >= 0 && static_cast<size_t>(id) < held.size() && held[id] != 0;
}

void PutList(Writer& w, const SortedIdList& list, const std::vector<char>& held) {
	uint32_t n = 0;
	for (const int32_t id : list.Ids()) n += Held(held, id) ? 1 : 0;
	w.U32(n);
	for (const int32_t id : list.Ids())
		if (Held(held, id)) w.I32(id);
}

// ascending, every id tracked
bool GetList(Reader& r, SortedIdList& list, const DenseIndex& index) {
	const uint32_t n = r.U32();
	if (!r.Ok() || n > static_cast<uint32_t>(index.Size()) || !r.Fits(n, ID_BYTES)) return false;
	int64_t last = -1;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || id <= last || !index.Has(id)) return false;
		last = id;
		list.Insert(id);
	}
	return true;
}

} // namespace

void Save(const State& s, const std::vector<char>& held, const Handed& h, Writer& w) {
	const DenseIndex& index = s.units.index;
	w.U32(static_cast<uint32_t>(index.Capacity()));
	uint32_t n = 0;
	for (const int32_t id : index.SlotIds()) n += Held(held, id) ? 1 : 0;
	w.U32(n);
	for (const int32_t id : index.SlotIds()) {   // slot order: the load gives each unit its old slot
		if (!Held(held, id)) continue;
		const DenseIndex::Slot slot = index.SlotOf(id);
		w.I32(id);
		w.U64(s.reissuing[slot]);
		const ReclaimStill& c = s.reclaim[slot];
		w.Bool(c.seen); w.I32(c.last); w.I32(c.since);
		const IdleAir& a = s.idleAir[slot];
		w.Bool(a.held); w.I32(a.mode);
		const UnloadPending& u = s.unload[slot];
		w.Bool(u.active); w.F32(u.x); w.F32(u.z);
		const TransferPending& t = s.transfer[slot];
		w.Bool(t.active); w.I32(t.team); w.I32(t.keep); w.I32(t.tries);
	}
	PutList(w, s.landers, held);
	PutList(w, s.transfers, held);

	w.Bool(h.atPlace);
	w.U32(h.rowCount);
	for (const int32_t p : h.passing) w.I32(p);
	w.U32(static_cast<uint32_t>(h.pickupReach.size()));
	for (const float f : h.pickupReach) w.F32(f);
	w.F32(h.shortOrderMu); w.F32(h.goalCellMu); w.F32(h.restShortMu); w.F32(h.reclaimLatencyS);
}

bool Load(State& s, Handed& h, Reader& r, int32_t defCount, std::vector<int32_t>& heldIds) {
	heldIds.clear();
	DenseIndex& index = s.units.index;
	const uint32_t capacity = r.U32();
	// not a fresh Init, or another unit limit
	if (!r.Ok() || capacity != static_cast<uint32_t>(index.Capacity()) || index.Size() != 0 || !s.landers.Empty()
	    || !s.transfers.Empty())
		return false;
	const uint32_t n = r.U32();
	if (!r.Ok() || n > capacity || !r.Fits(n, UNIT_BYTES)) return false;
	for (uint32_t k = 0; k < n; ++k) {
		const int32_t id = r.I32();
		const DenseIndex::Slot slot = r.Ok() ? s.units.AddUnit(id) : DenseIndex::NONE;
		// out of range (NONE) or repeated (its first slot): refused
		if (slot != static_cast<DenseIndex::Slot>(k)) return false;
		s.reissuing[slot] = r.U64();
		ReclaimStill& c = s.reclaim[slot];
		if (!GetBool(r, c.seen)) return false;
		c.last = r.I32(); c.since = r.I32();
		IdleAir& a = s.idleAir[slot];
		if (!GetBool(r, a.held)) return false;
		a.mode = r.I32();
		UnloadPending& u = s.unload[slot];
		if (!GetBool(r, u.active)) return false;
		u.x = r.F32(); u.z = r.F32();
		TransferPending& t = s.transfer[slot];
		if (!GetBool(r, t.active)) return false;
		t.team = r.I32(); t.keep = r.I32(); t.tries = r.I32();
		if (!r.Ok()) return false;
	}
	if (!GetList(r, s.landers, index) || !GetList(r, s.transfers, index)) return false;

	if (!GetBool(r, h.atPlace)) return false;
	h.rowCount = r.U32();
	for (int32_t& p : h.passing) {
		p = r.I32();
		if (!r.Ok() || p < 0) return false;   // Passing never counts below 0
	}
	const uint32_t defs = r.U32();
	if (!r.Ok() || defCount < 0 || defs > static_cast<uint32_t>(defCount) + 1 || !r.Fits(defs, FLOAT_BYTES)) return false;
	h.pickupReach.resize(defs);
	for (float& f : h.pickupReach) f = r.F32();
	h.shortOrderMu = r.F32(); h.goalCellMu = r.F32(); h.restShortMu = r.F32(); h.reclaimLatencyS = r.F32();
	if (!r.Ok()) return false;

	s.settingIdleMode = false;
	s.reissued.clear();
	heldIds.assign(index.SlotIds().begin(), index.SlotIds().end());
	std::sort(heldIds.begin(), heldIds.end());
	return true;
}

} // namespace KT1::Core::OrderRules
