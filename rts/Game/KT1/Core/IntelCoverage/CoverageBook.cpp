/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: see CoverageBook.h.

#include "Game/KT1/Core/IntelCoverage/CoverageBook.h"

#include <algorithm>
#include <utility>

#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::IntelCoverage {

void AddArmyTurn(std::vector<int32_t>& turns, int32_t allyTeam, bool gaia) {
	if (gaia) return;
	// Allied teams share detection but still count towards the grid period.
	const bool shared = std::find(turns.begin(), turns.end(), allyTeam) != turns.end();
	turns.push_back(shared ? NONE : allyTeam);
}

void SlotBook::Reset(size_t maxUnits) {
	*this = SlotBook{};
	pos.assign(maxUnits, 0);
	seen.assign(maxUnits, 0);
}

void SlotBook::Add(int32_t slot, int32_t unit) {
	if (period <= 0) return;
	auto& l = phases[unit % period];
	l.push_back(slot);
	if (place.size() <= static_cast<size_t>(slot)) place.resize(slot + 1, 0);
	place[slot] = static_cast<int32_t>(l.size());
}

void SlotBook::Del(int32_t slot, int32_t unit) {
	if (period <= 0) return;
	if (static_cast<size_t>(slot) >= place.size() || place[slot] == 0) return;
	auto& l = phases[unit % period];
	const int32_t p = place[slot], last = l.back();
	l[p - 1] = last;
	place[last] = p;
	l.pop_back();
	place[slot] = 0;
}

void SlotBook::Free(int32_t slot, UnitList& units) {
	const int32_t u = slots[slot];
	Del(slot, u);
	slots[slot] = NONE;
	pos[u] = 0;
	freed.push_back(slot);
	units.SlotIs(slot, NONE);
}

void SlotBook::SetPhases(int32_t m) {
	if (period == m) return;
	period = m;
	phases.assign(m, {});
	place.assign(slots.size(), 0);
	for (int32_t j = 1; j <= Count(); ++j)
		if (slots[j] != NONE) Add(j, slots[j]);
}

void SlotBook::Stable(UnitList& units) {
	raw.clear();
	units.All(raw);
	++pass;
	bool grew = false;
	for (const int32_t u : raw) {
		seen[u] = pass;
		if (pos[u] != 0) continue;
		int32_t j = 0;
		if (!freed.empty()) { j = freed.back(); freed.pop_back(); slots[j] = u; }
		else { j = Count() + 1; slots.push_back(u); }
		pos[u] = j;
		units.SlotIs(j, u);
		Add(j, u);
		fresh.push_back(j);
		grew = true;
	}
	const int32_t n = static_cast<int32_t>(raw.size());
	if (grew || live != n || listed != n)
		for (int32_t j = 1; j <= Count(); ++j)
			if (slots[j] != NONE && seen[slots[j]] != pass) Free(j, units);
	live = listed = n;
}

void SlotBook::Drop(int32_t slot, int32_t unit, UnitList& units) {
	if (UnitAt(slot) != unit || unit == NONE) return;
	Free(slot, units);
	--live;
	--listed;
	dirty = true;
}

void SlotBook::List(int32_t step, int32_t fullEvery, UnitList& units) {
	if (!dirty && dying.empty()) return;
	if (!dirty && step % fullEvery != 0) {
		// no create or give since the last list: only dying units can have left it; freed in slot order, as Stable frees them
		gone.clear();
		for (const int32_t u : dying)
			if (SlotOf(u) != 0 && !units.Exists(u)) gone.push_back(pos[u]);
		std::sort(gone.begin(), gone.end());
		for (const int32_t j : gone) Free(j, units);
		live -= static_cast<int32_t>(gone.size());
		listed -= static_cast<int32_t>(gone.size());
	} else {
		Stable(units);
		dirty = false;
	}
	std::erase_if(dying, [this](int32_t u) { return SlotOf(u) == 0; });
}

void SlotBook::Candidates(int32_t step, int32_t SG, int32_t FG, const std::set<int32_t>& freshUnits, std::vector<int32_t>& out) {
	out.clear();
	const int32_t ff = step % FG;
	for (int32_t p = ff; p < SG; p += FG) out.insert(out.end(), phases[p].begin(), phases[p].end());
	marks.assign(slots.size(), 0);
	const auto take = [&](int32_t j) {
		if (Due(slots[j], SG, FG, ff) || marks[j] != 0) return;
		marks[j] = 1;
		out.push_back(j);
	};
	for (const int32_t u : freshUnits)
		if (const int32_t j = SlotOf(u); j != 0) take(j);
	for (const int32_t j : fresh)
		if (slots[j] != NONE) take(j);
}

void SlotBook::Save(Registry::Writer& w) const {
	const auto list = [&w](const std::vector<int32_t>& l) {
		Registry::PutCount(w, l.size());
		for (const int32_t v : l) w.I32(v);
	};
	list(slots);
	list(freed);
	list(fresh);
	Registry::PutCount(w, dying.size());
	for (const int32_t u : dying) w.I32(u);
	Registry::PutCount(w, phases.size());
	for (const auto& l : phases) list(l);
	for (const int32_t v : {period, live, listed}) w.I32(v);
	w.Bool(dirty);
}

bool SlotBook::Load(Registry::Reader& r) {
	const auto list = [&r](std::vector<int32_t>& l) {
		size_t n = 0;
		if (!Registry::GetCount(r, n)) return false;
		l.assign(n, 0);
		for (int32_t& v : l) v = r.I32();
		return r.Ok();
	};
	const size_t max = pos.size();
	Reset(max);
	if (!list(slots) || slots.empty() || !list(freed) || !list(fresh)) return false;
	if (!Registry::GetIds(r, [this](int32_t u) { dying.insert(u); return u >= 0; })) return false;
	size_t n = 0;
	if (!Registry::GetCount(r, n)) return false;
	phases.assign(n, {});
	for (auto& l : phases) if (!list(l)) return false;
	period = r.I32(); live = r.I32(); listed = r.I32();
	dirty = r.Bool();
	if (!r.Ok() || period != static_cast<int32_t>(phases.size())) return false;
	for (int32_t j = 1; j <= Count(); ++j) {
		if (slots[j] == NONE) continue;
		if (slots[j] < 0 || static_cast<size_t>(slots[j]) >= max || pos[slots[j]] != 0) return false;
		pos[slots[j]] = j;
	}
	const auto ok = [this](int32_t j) { return j >= 1 && j <= Count(); };
	if (!std::all_of(freed.begin(), freed.end(), ok) || !std::all_of(fresh.begin(), fresh.end(), ok)) return false;
	place.assign(slots.size(), 0);
	for (const auto& l : phases)
		for (size_t i = 0; i < l.size(); ++i) {
			if (!ok(l[i]) || slots[l[i]] == NONE) return false;
			place[l[i]] = static_cast<int32_t>(i) + 1;
		}
	return true;
}

} // namespace KT1::Core::IntelCoverage
