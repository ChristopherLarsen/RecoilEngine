/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: what a saved game keeps of the timed rows (TimedSave.h). No engine include.

#include "Game/KT1/Core/TimedRules/TimedSave.h"

#include <cmath>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace KT1::Core::TimedRules {

namespace {

using Registry::Reader;
using Registry::Writer;

// DESIGN: the chunk's layout (TimedSave.h); the byte counts are the least each item takes, for Reader::Fits
constexpr size_t MOST = 1u << 22;          // DESIGN: far above any list the rows keep (units, log entries)
constexpr int32_t NO_REF = -2;              // DESIGN: LUA_NOREF
constexpr uint8_t HANDLE_MOST = 2;          // DESIGN: 1 LuaRules, 2 LuaGaia
constexpr size_t ID_BYTES = 4;              // DESIGN: an id
constexpr size_t UNIT_BYTES = 13;           // DESIGN: id, stunEnabled, the two masks
constexpr size_t ROW_BYTES = 5;             // DESIGN: state, due
constexpr size_t CHARGE_BYTES = 19;         // DESIGN: used, started, charging, drawn, pending, sent, weapon def (save 6: energy and speed after it)
constexpr size_t STUN_LOG_BYTES = 16;       // DESIGN: step, unit, weapon def, seconds
constexpr size_t SHOT_LOG_BYTES = 8;        // DESIGN: step, unit
constexpr size_t PULSE_ROW_BYTES = 12;      // DESIGN: id, ready, protected (save 7: owed and pending after it)
constexpr size_t PULSE_BYTES = 16;          // DESIGN: unit, team, fire step, slice
constexpr size_t FOOT_BYTES = 16;           // DESIGN: last x and z, travel, side
constexpr size_t TREAD_BYTES = 4;           // DESIGN: due step
static_assert(MAX_RULES < 32 && MAX_UNIT_WEAPONS < 32, "the slot masks are one U32");   // DESIGN: U32 bits

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool Blank(const RuleSlot& r) {
	const RuleSlot b;
	return r.state == b.state && r.due == b.due;
}
bool Blank(const ChargeSlot& c) {
	const ChargeSlot b;
	return c.used == b.used && c.started == b.started && c.charging == b.charging && SameBits(c.drawn, b.drawn)
		&& SameBits(c.pending, b.pending) && SameBits(c.sent, b.sent) && c.weaponDef == b.weaponDef
		&& SameBits(c.energy, b.energy) && SameBits(c.speed, b.speed) && SameBits(c.rest, b.rest);
}

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false past what is left, so a corrupt count cannot allocate without end
bool GetCount(Reader& r, size_t& n, size_t each) {
	n = r.U32();
	return r.Ok() && n <= MOST && r.Fits(n, each);
}

void Put(Writer& w, const SortedIdList& list) {
	PutCount(w, static_cast<size_t>(list.Size()));
	for (const SortedIdList::Id id : list) w.I32(id);
}
// ascending, unique and in the unit range, as Insert keeps it
bool Get(Reader& r, SortedIdList& list, int32_t maxIds) {
	size_t n = 0;
	if (!GetCount(r, n, ID_BYTES)) return false;
	list.Clear();
	int32_t last = NONE;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || id <= last || id >= maxIds) return false;
		list.Insert(id);
		last = id;
	}
	return true;
}

// everything back to what Init left (the row ids and effects stay)
void Clear(TimedState& s) {
	const std::span<const DenseIndex::Id> live = s.units.index.SlotIds();
	const std::vector<int32_t> ids(live.begin(), live.end());
	for (const int32_t id : ids) s.units.RemoveUnit(id);   // each removal blanks the columns' freed slot
	s.crushers.Clear();
	s.footfallers.Clear();
	s.treadCrushers.Clear();
	s.charging.Clear();
	s.pulsers.Clear();
	s.pulseCharging.Clear();
	s.pulses.clear();
	s.wheel.Init(WHEEL_BUCKETS, WHEEL_PER_BUCKET, s.maxIds);
	s.stunLog.clear();
	s.shotLog.clear();
	s.keepShots = false;
	s.lookStep = NONE;
	s.lookCount = 0;
}

} // namespace

void SaveHooks(const TimedHooks& h, Registry::Writer& w) {
	w.Bool(h.driven);
	w.U8(h.handle);
	w.I32(h.energyRequest);
	w.I32(h.look);
}

bool LoadHooks(TimedHooks& h, Registry::Reader& r) {
	h = TimedHooks{};
	h.driven = r.Bool();
	h.handle = r.U8();
	h.energyRequest = r.I32();
	h.look = r.I32();
	if (!r.Ok() || h.handle > HANDLE_MOST) return false;
	// a ref is a positive registry index, or none; a ref needs the Lua that made it
	for (const int32_t ref : {h.energyRequest, h.look})
		if ((ref != NO_REF && ref <= 0) || (ref != NO_REF && h.handle == 0)) return false;
	return true;
}

void Save(const TimedState& s, Registry::Writer& w) {
	w.I32(s.maxIds);
	PutCount(w, s.rowIds.size());
	for (const std::string& id : s.rowIds) w.Str(id);
	w.I32(s.wheel.Now());

	const std::span<const DenseIndex::Id> ids = s.units.index.SlotIds();   // slot order: Load makes the same slots
	PutCount(w, ids.size());
	for (size_t slot = 0; slot < ids.size(); ++slot) {
		w.I32(ids[slot]);
		w.U8(s.stunEnabled[static_cast<DenseIndex::Slot>(slot)]);
		const std::array<RuleSlot, MAX_RULES>& rows = s.rules[static_cast<DenseIndex::Slot>(slot)];
		uint32_t mask = 0;
		for (int32_t i = 0; i < MAX_RULES; ++i) if (!Blank(rows[i])) mask |= 1u << i;
		w.U32(mask);
		for (int32_t i = 0; i < MAX_RULES; ++i) {
			if (Blank(rows[i])) continue;
			w.U8(rows[i].state);
			w.I32(rows[i].due);
		}
		const std::array<ChargeSlot, MAX_UNIT_WEAPONS>& charges = s.charge[static_cast<DenseIndex::Slot>(slot)];
		mask = 0;
		for (int32_t i = 0; i < MAX_UNIT_WEAPONS; ++i) if (!Blank(charges[i])) mask |= 1u << i;
		w.U32(mask);
		for (int32_t i = 0; i < MAX_UNIT_WEAPONS; ++i) {
			const ChargeSlot& c = charges[i];
			if (Blank(c)) continue;
			w.Bool(c.used); w.Bool(c.started); w.Bool(c.charging);
			w.F32(c.drawn); w.F32(c.pending); w.F32(c.sent);
			w.I32(c.weaponDef);
			w.F32(c.energy); w.F32(c.speed);                             // save 6
			w.F32(c.rest);                                               // save 8
		}
	}
	Put(w, s.crushers);
	Put(w, s.charging);
	Put(w, s.footfallers);
	Put(w, s.treadCrushers);
	Put(w, s.pulsers);                                                   // save 4
	std::vector<size_t> rows;                                            // slot order, as the units above
	for (size_t slot = 0; slot < ids.size(); ++slot) {
		const DenseIndex::Slot sl = static_cast<DenseIndex::Slot>(slot);
		if (s.pulseReady[sl] != 0 || s.pulseProtected[sl] != 0) rows.push_back(slot);
	}
	PutCount(w, rows.size());
	for (const size_t slot : rows) {
		const DenseIndex::Slot sl = static_cast<DenseIndex::Slot>(slot);
		w.I32(ids[slot]); w.I32(s.pulseReady[sl]); w.I32(s.pulseProtected[sl]);
		w.F32(s.pulseOwed[sl]); w.F32(s.pulsePending[sl]);               // save 7
		w.F32(s.pulseRest[sl]);                                          // save 8
	}
	PutCount(w, s.pulses.size());
	for (const ActivePulse& p : s.pulses) { w.I32(p.unit); w.I32(p.team); w.I32(p.fireStep); w.I32(p.slice); }
	for (const SortedIdList::Id id : s.footfallers) {                    // save 5: in the lists' order
		const DenseIndex::Slot sl = s.units.index.SlotOf(id);
		w.F32(s.footfallLastX[sl]); w.F32(s.footfallLastZ[sl]); w.F32(s.footfallTravelled[sl]); w.I32(s.footfallSide[sl]);
	}
	for (const SortedIdList::Id id : s.treadCrushers) w.I32(s.treadDueStep[s.units.index.SlotOf(id)]);
	w.I32(s.lookStep);
	w.I32(s.lookCount);
	PutCount(w, s.stunLog.size());
	for (const StunLogEntry& e : s.stunLog) { w.I32(e.step); w.I32(e.unit); w.I32(e.weaponDef); w.F32(e.seconds); }
	PutCount(w, s.shotLog.size());
	for (const ShotLogEntry& e : s.shotLog) { w.I32(e.step); w.I32(e.unit); }
	w.Bool(s.keepShots);
}

bool Load(TimedState& s, const TimedContext& cx, Registry::Reader& r, uint32_t version) {
	Clear(s);
	if (r.I32() != s.maxIds || !r.Ok()) return false;                   // another unit limit: the wheel keys differ
	size_t n = 0;
	if (!GetCount(r, n, ID_BYTES) || n != s.rowIds.size()) return false;      // another row list: the slots are by row
	for (const std::string& id : s.rowIds)
		if (r.Str() != id || !r.Ok()) return false;
	const int32_t now = r.I32();
	if (!r.Ok()) return false;
	s.wheel.Init(WHEEL_BUCKETS, WHEEL_PER_BUCKET, s.maxIds, now);

	if (!GetCount(r, n, UNIT_BYTES) || n > static_cast<size_t>(s.maxIds)) return false;
	const uint32_t rowBits = (1u << s.rowIds.size()) - 1;   // a row past the list is never armed (Init keeps MAX_RULES)
	const uint32_t weaponBits = (1u << MAX_UNIT_WEAPONS) - 1;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !s.units.index.InRange(id) || s.units.index.Has(id)) return false;   // out of range or twice
		const DenseIndex::Slot slot = s.units.AddUnit(id);
		if (slot != static_cast<DenseIndex::Slot>(i)) return false;
		s.stunEnabled[slot] = r.U8();
		uint32_t mask = r.U32();
		if (!r.Ok() || (mask & ~rowBits) != 0) return false;
		std::array<RuleSlot, MAX_RULES>& rows = s.rules[slot];
		for (int32_t k = 0; k < MAX_RULES; ++k) {
			if ((mask & (1u << k)) == 0) continue;
			if (!r.Fits(1, ROW_BYTES)) return false;
			rows[k].state = r.U8();
			rows[k].due = r.I32();
			if (Blank(rows[k])) return false;                                  // written as a bit only
		}
		mask = r.U32();
		if (!r.Ok() || (mask & ~weaponBits) != 0) return false;
		std::array<ChargeSlot, MAX_UNIT_WEAPONS>& charges = s.charge[slot];
		for (int32_t k = 0; k < MAX_UNIT_WEAPONS; ++k) {
			if ((mask & (1u << k)) == 0) continue;
			if (!r.Fits(1, CHARGE_BYTES)) return false;
			ChargeSlot& c = charges[k];
			c.used = r.Bool(); c.started = r.Bool(); c.charging = r.Bool();
			c.drawn = r.F32(); c.pending = r.F32(); c.sent = r.F32();
			c.weaponDef = r.I32();
			if (version >= 6) {   // save 6: an older charge under way takes its unit's values at the next step
				c.energy = r.F32(); c.speed = r.F32();
				if (!r.Ok() || !(c.energy >= 0) || !(c.speed >= 0)) return false;   // also not a number
			}
			if (version >= 8) {   // save 8: an older save's running tick starts whole
				c.rest = r.F32();
				if (!r.Ok() || !std::isfinite(c.rest) || c.rest < 0) return false;
			}
			if (Blank(c)) return false;
			// a used slot is read by its weapon def's charge: one this run has (RunCharges, ChargeGrant)
			if (c.used && (c.weaponDef <= 0 || c.weaponDef >= static_cast<int32_t>(cx.defs.charges.size())
				|| cx.defs.charges[c.weaponDef].cost <= 0)) return false;
		}
	}
	if (!Get(r, s.crushers, s.maxIds) || !Get(r, s.charging, s.maxIds) || !Get(r, s.footfallers, s.maxIds) || !Get(r, s.treadCrushers, s.maxIds)) return false;
	if (version >= 4) {   // save 4: the stun pulse (a save 3 has none)
		if (!Get(r, s.pulsers, s.maxIds)) return false;
		for (const SortedIdList::Id id : s.pulsers) if (!s.units.index.Has(id)) return false;
		if (!GetCount(r, n, PULSE_ROW_BYTES)) return false;
		for (size_t i = 0; i < n; ++i) {
			const int32_t id = r.I32(), ready = r.I32(), guard = r.I32();
			const DenseIndex::Slot slot = r.Ok() && s.units.index.InRange(id) && s.units.index.Has(id) ? s.units.index.SlotOf(id) : DenseIndex::NONE;
			if (slot == DenseIndex::NONE || (ready == 0 && guard == 0)) return false;
			s.pulseReady[slot] = ready;
			s.pulseProtected[slot] = guard;
			if (version >= 7) {   // save 7: a pulse fired before an older save is paid for
				const float owed = r.F32(), pending = r.F32();
				if (!r.Ok() || !std::isfinite(owed) || !std::isfinite(pending) || owed < 0 || pending < 0) return false;
				s.pulseOwed[slot] = owed;
				s.pulsePending[slot] = pending;
				if (owed > 0) s.pulseCharging.Insert(id);
			}
			if (version >= 8) {
				s.pulseRest[slot] = r.F32();
				if (!r.Ok() || !std::isfinite(s.pulseRest[slot]) || s.pulseRest[slot] < 0) return false;
			}
		}
		if (!GetCount(r, n, PULSE_BYTES)) return false;
		s.pulses.assign(n, {});
		for (ActivePulse& p : s.pulses) {
			p.unit = r.I32(); p.team = r.I32(); p.fireStep = r.I32(); p.slice = r.I32();
			if (!r.Ok() || !s.units.index.InRange(p.unit) || p.slice < 1) return false;
		}
	}
	if (version >= 5) {   // save 5: the footfall and tread timers (an older save seeds them at the first step)
		if (!r.Fits(static_cast<size_t>(s.footfallers.Size()), FOOT_BYTES)) return false;
		for (const SortedIdList::Id id : s.footfallers) {
			if (!s.units.index.Has(id)) return false;
			const DenseIndex::Slot slot = s.units.index.SlotOf(id);
			s.footfallLastX[slot] = r.F32(); s.footfallLastZ[slot] = r.F32(); s.footfallTravelled[slot] = r.F32();
			const int32_t side = r.I32();
			if (!r.Ok() || side < -FOOTFALL_LAST || side > FOOTFALL_LAST) return false;
			s.footfallSide[slot] = side;
		}
		if (!r.Fits(static_cast<size_t>(s.treadCrushers.Size()), TREAD_BYTES)) return false;
		for (const SortedIdList::Id id : s.treadCrushers) {
			if (!s.units.index.Has(id)) return false;
			s.treadDueStep[s.units.index.SlotOf(id)] = r.I32();
		}
	}
	s.lookStep = r.I32();
	s.lookCount = r.I32();
	if (!GetCount(r, n, STUN_LOG_BYTES)) return false;
	s.stunLog.assign(n, {});
	for (StunLogEntry& e : s.stunLog) { e.step = r.I32(); e.unit = r.I32(); e.weaponDef = r.I32(); e.seconds = r.F32(); }
	if (!GetCount(r, n, SHOT_LOG_BYTES)) return false;
	s.shotLog.assign(n, {});
	for (ShotLogEntry& e : s.shotLog) { e.step = r.I32(); e.unit = r.I32(); }
	s.keepShots = r.Bool();
	if (!r.Ok()) return false;

	// the live rows' ends, as Arm scheduled them (Schedule keeps a due at or before `now` for the next step)
	for (const DenseIndex::Id id : s.units.index.AscendingIds())
		for (int32_t k = 0; k < static_cast<int32_t>(s.rowIds.size()) && k < MAX_RULES; ++k) {
			const RuleSlot& row = s.rules[s.units.index.SlotOf(id)][k];
			if (row.state != 0) s.wheel.Schedule(k * s.maxIds + id, row.due);
		}
	return true;
}

} // namespace KT1::Core::TimedRules
