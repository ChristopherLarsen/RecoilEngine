/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// S30 / H06: little-endian continuation state. Save dense indices in slot order, including swap-remove history.

#include "Game/KT1/Core/FxEvents/FxSave.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace KT1::Core::Fx {
namespace {

using Registry::Reader;
using Registry::Writer;

constexpr size_t WORD = 4;                 // DESIGN: bytes of one I32/U32/F32 in the v1 chunk
constexpr size_t VEC = 3 * WORD;            // DESIGN: a Vec3

struct Write {
	Writer& io;
	void Field(uint8_t v) { io.U8(v); }
	void Field(uint32_t v) { io.U32(v); }
	void Field(int32_t v) { io.I32(v); }
	void Field(int64_t v) { io.I64(v); }
	void Field(float v) { io.F32(v); }
	void Field(const Vec3& v) { (*this)(v.x, v.y, v.z); }
	template<class... T> void operator()(const T&... v) { (Field(v), ...); }
};

struct Read {
	Reader& io;
	bool finite = true;
	void Field(uint8_t& v) { v = io.U8(); }
	void Field(uint32_t& v) { v = io.U32(); }
	void Field(int32_t& v) { v = io.I32(); }
	void Field(int64_t& v) { v = io.I64(); }
	void Field(float& v) {
		v = io.F32();
		finite = finite && std::isfinite(v);
	}
	void Field(Vec3& v) { (*this)(v.x, v.y, v.z); }
	template<class... T> void operator()(T&... v) { (Field(v), ...); }
	bool Ok() const { return io.Ok() && finite; }
};

bool Count(Reader& r, size_t& n, size_t most, size_t bytes) {
	n = r.U32();
	return r.Ok() && n <= most && r.Fits(n, bytes);
}

template<class T, class Fields>
void PutVector(Write& w, const std::vector<T>& rows, Fields fields) {
	w.io.U32(static_cast<uint32_t>(rows.size()));
	for (const auto& row : rows) fields(w, row);
}

template<class T, class Fields>
bool GetVector(Read& r, std::vector<T>& rows, size_t bytes, Fields fields) {
	size_t n = 0;
	// The H06 block already has a size limit. Use the bytes remaining as the bound for histories that can grow.
	if (!Count(r.io, n, rows.max_size(), bytes)) return false;
	rows.resize(n);
	for (auto& row : rows) fields(r, row);
	return r.Ok();
}

template<class T>
void PutFlat(Write& w, const std::vector<T>& values) {
	PutVector(w, values, [](auto& a, const auto& value) { a(value); });
}

template<class T>
bool GetFlat(Read& r, std::vector<T>& values, size_t bytes) {
	size_t n = 0;
	if (!Count(r.io, n, values.size(), bytes) || n != values.size()) return false;
	for (auto& value : values) r(value);
	return r.Ok();
}

template<class Fields>
void PutDense(Write& w, const DenseIndex& index, Fields fields) {
	w.io.U32(static_cast<uint32_t>(index.Size()));
	for (DenseIndex::Slot slot = 0; slot < index.Size(); ++slot) {
		w(index.IdOf(slot));
		fields(w, slot);
	}
}

template<class Fields>
bool GetDense(Read& r, DenseIndex& index, size_t bytes, Fields fields) {
	size_t n = 0;
	if (!Count(r.io, n, index.Capacity(), WORD + bytes)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.io.I32();
		if (!r.io.Ok() || !index.InRange(id) || index.Has(id)) return false;
		if (!fields(r, index.Add(id))) return false;
	}
	return r.Ok();
}

constexpr auto KEY = [](auto& a, auto& x) { a(x.key, x.step); };
constexpr auto BEAMLAST = [](auto& a, auto& x) { a(x.key, x.step, x.x, x.z); };
constexpr auto PENDING = [](auto& a, auto& x) { a(x.at, x.set, x.unit, x.defId, x.pos, x.scale); };
constexpr auto WAIT = [](auto& a, auto& x) { a(x.x, x.z, x.reach, x.show, x.ends, x.unit, x.defId, x.sx, x.sy, x.sz); };
constexpr auto PENDING_V2 = [](auto& a, auto& x) { a(x.at, x.set, x.unit, x.defId, x.pos); };
constexpr auto WAIT_V2 = [](auto& a, auto& x) { a(x.x, x.z, x.reach, x.show, x.ends); };
constexpr auto HIDDEN = [](auto& a, auto& x) { a(x.feature, x.show, x.live, x.noDraw); };
constexpr auto ID = [](auto& a, auto& x) { a(x); };
constexpr auto MISSILE = [](auto& a, auto& x) {
	a(x.key, x.id, x.strategic, x.launched, x.turned, x.x, x.z, x.gx, x.gz,
		x.progress, x.pathLength, x.turnProgress, x.turnLength);
};
constexpr auto WRECK = [](auto& a, auto& x) { a(x.nextSeq, x.lastThud, x.budgetStep, x.budget, x.clearedStep); };
constexpr auto LIMITS = [](auto& a, auto& x) {
	a(x.intercepts, x.spawnedTotal, x.limitStep, x.abilityUsed, x.scriptUsed, x.scorchUsed, x.blastUsed);
};
constexpr auto PLACED = [](auto& a, auto& x, DenseIndex::Slot i) { a(x.seq[i], x.pose[i], x.posed[i], x.thudAt[i]); };
constexpr auto MOVING = [](auto& a, auto& x, DenseIndex::Slot i) {
	a(x.impulse[i], x.vel[i], x.rot[i], x.spin[i], x.air[i], x.tilted[i]);
};
constexpr auto DAMAGE = [](auto& a, auto& x, DenseIndex::Slot i) { for (auto& c : x.stateNext) a(c[i]); };

bool SortedKeys(const std::vector<KeyStep>& rows) {
	return std::adjacent_find(rows.begin(), rows.end(),
		[](const KeyStep& a, const KeyStep& b) { return a.key >= b.key; }) == rows.end();
}

bool LoadWrecks(Read& r, WreckState& wrecks) {
	WRECK(r, wrecks);
	if (wrecks.nextSeq < 0 || wrecks.budget < 0) return false;
	return GetDense(r, wrecks.placed, 2 * WORD + VEC + 1, [&](Read& a, auto slot) {
		PLACED(a, wrecks, slot);
		return wrecks.posed[slot] <= 1 && wrecks.seq[slot] >= 0 && wrecks.seq[slot] <= wrecks.nextSeq;
	}) && GetDense(r, wrecks.moving, 4 * VEC + 2, [&](Read& a, auto slot) {
		MOVING(a, wrecks, slot);
		return wrecks.air[slot] <= 1 && wrecks.tilted[slot] <= 1;
	});
}

bool LoadStrategic(Read& r, StrategicState& strategic) {
	r(strategic.nextId);
	if (strategic.nextId < 0 ||
		!GetVector(r, strategic.tracked, 10 * WORD + 3, MISSILE) ||
		!GetVector(r, strategic.interceptors, WORD, ID)) return false;
	int32_t previous = 0;
	for (const TrackedMissile& missile : strategic.tracked) {
		if (missile.id <= previous || missile.id > strategic.nextId || missile.strategic > 1 ||
			missile.launched > 1 || missile.turned > 1) return false;
		previous = missile.id;
	}
	strategic.retell = true;
	return true;
}

bool LoadWaiting(Read& r, FxState& got, uint32_t version) {
	if (version < SAVE_VERSION)   // DESIGN: version 2's rows
		return GetVector(r, got.pending, 4 * WORD + VEC, PENDING_V2) && GetVector(r, got.hideWaits, 5 * WORD, WAIT_V2);
	return GetVector(r, got.pending, 5 * WORD + VEC, PENDING) && GetVector(r, got.hideWaits, 10 * WORD, WAIT);
}

} // namespace

void Budget::Save(Registry::Writer& out) const {
	Write w{out};
	w(scale, secondUsed, stepUsed);
	for (const auto* counts : {&stats.requested, &stats.spawned, &stats.dropped})
		for (uint32_t n : *counts) w(n);
	w(stats.off, stats.second, stats.step);
}

bool Budget::Load(Registry::Reader& in) {
	Read r{in};
	BudgetStats counts;
	float savedScale = 0.0f;
	int32_t second = 0, step = 0;
	r(savedScale, second, step);
	for (auto* stat : {&counts.requested, &counts.spawned, &counts.dropped})
		for (uint32_t& n : *stat) r(n);
	r(counts.off, counts.second, counts.step);
	if (!r.Ok() || step < 0 || second < step) return false;
	SetScale(savedScale);
	stats = counts;
	secondUsed = second;
	stepUsed = step;
	return true;
}

void SaveFxState(const FxState& state, Registry::Writer& out, HiddenAtSave isHidden) {
	Write w{out};
	state.budget.Save(out);
	PutFlat(w, state.lastConfirm);
	PutFlat(w, state.lastGated);
	PutFlat(w, state.hasGated);
	PutVector(w, state.contact, KEY);
	PutVector(w, state.beamBlast, KEY);
	PutVector(w, state.beamMark, BEAMLAST);
	LIMITS(w, state);
	PutDense(w, state.building, [&](auto& a, auto i) { a(state.slot[i]); });
	PutDense(w, state.damaged, [&](auto& a, auto i) { DAMAGE(a, state, i); });
	PutVector(w, state.pending, PENDING);
	PutVector(w, state.hideWaits, WAIT);
	PutVector(w, state.hidden, [&](Write& a, const HiddenFeature& feature) {
		HiddenFeature saved = feature;
		if (isHidden != nullptr) saved.noDraw = saved.live && isHidden(saved.feature);
		HIDDEN(a, saved);
	});
	WRECK(w, state.wrecks);
	PutDense(w, state.wrecks.placed, [&](auto& a, auto i) { PLACED(a, state.wrecks, i); });
	PutDense(w, state.wrecks.moving, [&](auto& a, auto i) { MOVING(a, state.wrecks, i); });
	w(state.strategic.nextId);
	PutVector(w, state.strategic.tracked, MISSILE);
	PutVector(w, state.strategic.interceptors, ID);
}

bool LoadFxState(FxState& state, Registry::Reader& in, const FxEventsConfig& config, const FxDefs& defs, uint32_t version) {
	if (version < MIN_SAVE_VERSION || version > SAVE_VERSION) return false;
	const FxCapacity capacity{state.building.Capacity(), state.wrecks.placed.Capacity(), static_cast<int32_t>(state.hasGated.size())};
	FxState got;
	InitFx(got, config, capacity, state.budget.ScaleValue());
	Read r{in};
	if (!got.budget.Load(in) || !GetFlat(r, got.lastConfirm, WORD) ||
		!GetFlat(r, got.lastGated, VEC) || !GetFlat(r, got.hasGated, 1) ||
		!GetVector(r, got.contact, 3 * WORD, KEY) || !GetVector(r, got.beamBlast, 3 * WORD, KEY) ||
		!GetVector(r, got.beamMark, 5 * WORD, BEAMLAST)) return false;
	if (std::any_of(got.hasGated.begin(), got.hasGated.end(), [](uint8_t n) { return n > 1; }) ||
		!SortedKeys(got.contact) || !SortedKeys(got.beamBlast) ||
		!std::is_sorted(got.beamMark.begin(), got.beamMark.end(), [](const BeamLast& a, const BeamLast& b) { return a.key < b.key; })) return false;
	LIMITS(r, got);
	if (got.abilityUsed < 0 || got.scriptUsed < 0 || got.scorchUsed < 0 || got.blastUsed < 0) return false;
	if (!GetDense(r, got.building, 1, [&](Read& a, auto i) {
			a(got.slot[i]);
			return got.slot[i] > 0 && got.slot[i] <= BUILD_SLOTS;
		}) || !GetDense(r, got.damaged, DEATH_STATES * WORD, [&](Read& a, auto i) {
			DAMAGE(a, got, i);
			return true;
		})) return false;
	if (!LoadWaiting(r, got, version) ||
		!GetVector(r, got.hidden, 2 * WORD + 2, HIDDEN)) return false;
	for (const PendingSet& p : got.pending) {
		// Unknown sets are allowed, as in SpawnSet. A queued emitter can outlive the originating unit.
		if (p.unit < 0 || p.unit >= capacity.units || p.defId < 0 || static_cast<size_t>(p.defId) >= defs.units.size()) return false;
	}
	for (const HideWait& w : got.hideWaits)
		if (w.unit < -1 || w.unit >= capacity.units || w.defId < -1 || w.defId >= static_cast<int32_t>(defs.units.size())) return false;
	for (const HiddenFeature& h : got.hidden)
		if (h.feature < 0 || h.feature >= capacity.features || h.live > 1 || h.noDraw > h.live) return false;
	if (!LoadWrecks(r, got.wrecks) || !LoadStrategic(r, got.strategic) || !r.Ok() || !in.AtEnd()) return false;
	state = std::move(got);
	return true;
}

} // namespace KT1::Core::Fx
