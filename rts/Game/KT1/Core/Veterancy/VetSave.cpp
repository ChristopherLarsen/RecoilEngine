/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy core: what a saved game keeps of veterancy (VetSave.h). No engine include.

#include "Game/KT1/Core/Veterancy/VetSave.h"

#include <span>
#include <vector>

namespace KT1::Core::Veterancy {

namespace {

using Registry::Reader;
using Registry::Writer;

// DESIGN: the chunk's layout (VetSave.h); the byte counts are the least each item takes, for Reader::Fits
constexpr size_t MOST = 1u << 22;          // DESIGN: far above any list veterancy keeps (units, shares, cargo)
constexpr int32_t NO_REF = -2;              // DESIGN: LUA_NOREF
constexpr uint8_t HANDLE_MOST = 2;          // DESIGN: 1 LuaRules, 2 LuaGaia
constexpr size_t ID_BYTES = 4;              // DESIGN: an id, or a float
constexpr size_t UNIT_BYTES = 47;           // DESIGN: a unit's fixed fields and its three counts
constexpr size_t SHARE_BYTES = 8;           // DESIGN: attacker, damage

void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }
// a count read back: false past what is left, so a corrupt count cannot allocate without end
bool GetCount(Reader& r, size_t& n, size_t each) {
	n = r.U32();
	return r.Ok() && n <= MOST && r.Fits(n, each);
}

void Put(Writer& w, const std::vector<int32_t>& ids) {
	PutCount(w, ids.size());
	for (const int32_t id : ids) w.I32(id);
}
// ascending, unique and in the unit range, as the core keeps them
bool Get(Reader& r, std::vector<int32_t>& ids, int32_t maxIds) {
	size_t n = 0;
	if (!GetCount(r, n, ID_BYTES)) return false;
	ids.assign(n, NONE);
	int32_t last = NONE;
	for (int32_t& id : ids) {
		id = r.I32();
		if (!r.Ok() || id <= last || id >= maxIds) return false;
		last = id;
	}
	return true;
}

void Clear(VetState& s) {
	const std::span<const DenseIndex::Id> live = s.units.index.SlotIds();
	const std::vector<int32_t> ids(live.begin(), live.end());
	for (const int32_t id : ids) s.units.RemoveUnit(id);   // each removal blanks the columns' freed slot
	s.regenerating.Clear();
}

} // namespace

void SaveRule(const VetRuleSave& k, Registry::Writer& w) {
	w.Bool(k.running);
	w.Bool(k.driven);
	w.U8(k.handle);
	w.I32(k.carrier);
	w.I32(k.stored);
	w.Bool(k.hasFixture);
	w.Str(k.hasFixture ? k.fixture : std::string());
}

bool LoadRule(VetRuleSave& k, Registry::Reader& r) {
	k = VetRuleSave{};
	k.running = r.Bool();
	k.driven = r.Bool();
	k.handle = r.U8();
	k.carrier = r.I32();
	k.stored = r.I32();
	k.hasFixture = r.Bool();
	k.fixture = r.Str();
	if (!r.Ok() || k.handle > HANDLE_MOST || (!k.hasFixture && !k.fixture.empty())) return false;
	// a ref is a positive registry index, or none; a ref needs the Lua that made it
	for (const int32_t ref : {k.carrier, k.stored})
		if ((ref != NO_REF && ref <= 0) || (ref != NO_REF && k.handle == 0)) return false;
	return true;
}

void Save(const VetState& s, Registry::Writer& w) {
	w.I32(s.units.index.Capacity());
	const std::span<const DenseIndex::Id> ids = s.units.index.SlotIds();   // slot order: Load makes the same slots
	PutCount(w, ids.size());
	for (size_t i = 0; i < ids.size(); ++i) {
		const DenseIndex::Slot slot = static_cast<DenseIndex::Slot>(i);
		w.I32(ids[i]);
		w.F32(s.xp[slot]);
		w.U8(s.hasXp[slot]);
		w.U8(s.level[slot]);
		w.F32(s.baseMax[slot]);
		w.F32(s.cost[slot]);
		w.F32(s.regen[slot]);
		w.U8(s.captureNow[slot]);
		PutCount(w, s.dealt[slot].size());
		for (const VetShare& sh : s.dealt[slot]) { w.I32(sh.attacker); w.F32(sh.damage); }
		w.F32(s.dealtSum[slot]);
		Put(w, s.victims[slot]);
		PutCount(w, s.cargoDue[slot].size());
		for (const float m : s.cargoDue[slot]) w.F32(m);
		w.I32(s.cargoStep[slot]);
		w.I32(s.cargoPaid[slot]);
	}
	PutCount(w, static_cast<size_t>(s.regenerating.Size()));
	for (const SortedIdList::Id id : s.regenerating) w.I32(id);
}

bool Load(VetState& s, Registry::Reader& r) {
	Clear(s);
	const int32_t maxIds = s.units.index.Capacity();
	if (r.I32() != maxIds || !r.Ok()) return false;                    // another unit limit
	size_t n = 0;
	if (!GetCount(r, n, UNIT_BYTES) || n > static_cast<size_t>(maxIds)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !s.units.index.InRange(id) || s.units.index.Has(id)) return false;   // out of range or twice
		const DenseIndex::Slot slot = s.units.AddUnit(id);
		if (slot != static_cast<DenseIndex::Slot>(i)) return false;
		s.xp[slot] = r.F32();
		s.hasXp[slot] = r.U8();
		s.level[slot] = r.U8();
		s.baseMax[slot] = r.F32();
		s.cost[slot] = r.F32();
		s.regen[slot] = r.F32();
		s.captureNow[slot] = r.U8();
		size_t m = 0;
		if (!GetCount(r, m, SHARE_BYTES)) return false;
		std::vector<VetShare>& dealt = s.dealt[slot];
		dealt.assign(m, {});
		int32_t last = NONE;
		for (VetShare& sh : dealt) {                                    // ascending attacker: VetUnitDamaged's lower_bound
			sh.attacker = r.I32();
			sh.damage = r.F32();
			if (!r.Ok() || sh.attacker <= last || sh.attacker >= maxIds) return false;
			last = sh.attacker;
		}
		s.dealtSum[slot] = r.F32();
		if (!Get(r, s.victims[slot], maxIds)) return false;
		if (!GetCount(r, m, ID_BYTES)) return false;
		s.cargoDue[slot].assign(m, 0.0f);
		for (float& f : s.cargoDue[slot]) f = r.F32();
		s.cargoStep[slot] = r.I32();
		s.cargoPaid[slot] = r.I32();
		if (!r.Ok()) return false;
	}
	std::vector<int32_t> regen;
	if (!Get(r, regen, maxIds)) return false;
	for (const int32_t id : regen) s.regenerating.Insert(id);
	return r.Ok();
}

} // namespace KT1::Core::Veterancy
