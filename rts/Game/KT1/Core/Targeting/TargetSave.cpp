/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: the saved-game chunk (TargetSave.h). No engine include.

#include "Game/KT1/Core/Targeting/TargetSave.h"

namespace KT1::Core::Targeting {

using Registry::Reader;
using Registry::Writer;

namespace {

constexpr uint8_t LAST_REFUSAL = static_cast<uint8_t>(Refusal::CannotTarget);
constexpr size_t UNIT_BYTES = 4 + MAX_UNIT_WEAPONS * 8 + 4 + 4 + (1 + 1 + 4) + (1 + 4 + 4 + 1);   // DESIGN: one unit record, the bytes PutUnit writes
constexpr size_t SHOT_BYTES = 4 + 4 + 4;   // DESIGN: one shot, the bytes SaveTargeting writes
constexpr size_t ID_BYTES = 4;   // DESIGN: one gunner id

void PutUnit(Writer& w, const TargetState& s, DenseIndex::Slot i) {
	w.I32(s.units.index.IdOf(i));
	for (int32_t n = 0; n < MAX_UNIT_WEAPONS; ++n) { w.I32(s.guns[i].target[n]); w.I32(s.guns[i].scanDue[n]); }
	w.I32(s.focus[i]);
	w.F32(s.inFlight[i]);
	w.Bool(s.answer[i].allow);
	w.U8(static_cast<uint8_t>(s.answer[i].reason));
	w.I32(s.answer[i].step);
	w.Bool(s.gunner[i].present);
	w.I32(s.gunner[i].target);
	w.I32(s.gunner[i].nextScan);
	w.Bool(s.gunner[i].noticing);
}

bool GetUnit(Reader& r, TargetState& s, size_t k) {
	const int32_t id = r.I32();
	if (!r.Ok() || !s.units.index.InRange(id) || s.units.index.Has(id)) return false;
	const DenseIndex::Slot slot = s.units.AddUnit(id);
	if (slot != static_cast<DenseIndex::Slot>(k)) return false;   // slot order: each unit gets its old slot
	for (int32_t n = 0; n < MAX_UNIT_WEAPONS; ++n) { s.guns[slot].target[n] = r.I32(); s.guns[slot].scanDue[n] = r.I32(); }
	s.focus[slot] = r.I32();
	s.inFlight[slot] = r.F32();
	s.answer[slot].allow = r.Bool();
	const uint8_t reason = r.U8();
	if (reason > LAST_REFUSAL) return false;
	s.answer[slot].reason = static_cast<Refusal>(reason);
	s.answer[slot].step = r.I32();
	s.gunner[slot].present = r.Bool();
	s.gunner[slot].target = r.I32();
	s.gunner[slot].nextScan = r.I32();
	s.gunner[slot].noticing = r.Bool();
	return r.Ok();
}

} // namespace

void SaveTargeting(const TargetState& s, const RuleSave& rule, Writer& w) {
	w.Bool(rule.atPlace);
	w.Bool(rule.luaStepsGuns);
	w.Bool(rule.preGamePending);
	w.F32(rule.engageInsetMu);
	w.F32(rule.retargetSkipS);
	w.F32(rule.overkillFactor);
	w.I32(rule.scanExtraTicks);
	w.Bool(rule.lineFriends);
	const DenseIndex& index = s.units.index;
	w.U32(static_cast<uint32_t>(index.Capacity()));
	w.U32(static_cast<uint32_t>(index.Size()));
	for (DenseIndex::Slot i = 0; i < index.Size(); ++i) PutUnit(w, s, i);
	const auto gunners = s.gunners.Ids();
	w.U32(static_cast<uint32_t>(gunners.size()));
	for (const int32_t id : gunners) w.I32(id);
	w.U32(static_cast<uint32_t>(s.shots.size()));
	for (const FlightShot& f : s.shots) { w.I32(f.projectile); w.I32(f.target); w.F32(f.damage); }
}

bool LoadTargeting(TargetState& s, RuleSave& rule, Reader& r) {
	rule.atPlace = r.Bool();
	rule.luaStepsGuns = r.Bool();
	rule.preGamePending = r.Bool();
	rule.engageInsetMu = r.F32();
	rule.retargetSkipS = r.F32();
	rule.overkillFactor = r.F32();
	rule.scanExtraTicks = r.I32();
	rule.lineFriends = r.Bool();
	if (!r.Ok() || rule.preGamePending) return false;
	DenseIndex& index = s.units.index;
	if (r.U32() != static_cast<uint32_t>(index.Capacity()) || !r.Ok()) return false;
	if (index.Size() != 0 || s.gunners.Size() != 0 || !s.shots.empty()) return false;   // not a fresh Init
	const uint32_t count = r.U32();
	if (!r.Fits(count, UNIT_BYTES) || count > static_cast<uint32_t>(index.Capacity())) return false;
	for (size_t k = 0; k < count; ++k)
		if (!GetUnit(r, s, k)) return false;
	const uint32_t nGunners = r.U32();
	if (!r.Fits(nGunners, ID_BYTES) || nGunners > count) return false;
	int32_t last = NONE;
	for (uint32_t k = 0; k < nGunners; ++k) {
		const int32_t id = r.I32();
		// ascending, and a unit with a record that says it has the gun
		if (!r.Ok() || id <= last || !index.Has(id) || !s.gunner[index.SlotOf(id)].present) return false;
		s.gunners.Insert(id);
		last = id;
	}
	for (DenseIndex::Slot i = 0; i < index.Size(); ++i)   // and every record with the gun is listed
		if (s.gunner[i].present && !s.gunners.Contains(index.IdOf(i))) return false;
	const uint32_t nShots = r.U32();
	if (!r.Fits(nShots, SHOT_BYTES)) return false;
	s.shots.reserve(nShots);
	int32_t lastShot = NONE;
	for (uint32_t k = 0; k < nShots; ++k) {
		FlightShot f;
		f.projectile = r.I32();
		f.target = r.I32();
		f.damage = r.F32();
		if (!r.Ok() || f.projectile <= lastShot) return false;   // ascending projectile id
		s.shots.push_back(f);
		lastShot = f.projectile;
	}
	return r.Ok() && r.AtEnd();
}

} // namespace KT1::Core::Targeting
