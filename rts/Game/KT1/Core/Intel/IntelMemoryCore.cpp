/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: intel memory (IntelMemoryCore.h).

#include "IntelMemoryCore.h"

#include <algorithm>
#include <utility>

namespace KT1::Core::IntelMemory {

namespace {
	bool In(std::span<const int> group, int allyTeam) { return std::find(group.begin(), group.end(), allyTeam) != group.end(); }
}

const Memory::Army* Memory::Find(int a) const {
	const auto it = armies.find(a);
	return it == armies.end() ? nullptr : &it->second;
}

const std::map<int, Record>* Memory::Records(int a) const {
	const Army* army = Find(a);
	return army == nullptr ? nullptr : &army->records;
}

const std::map<int, Mark>* Memory::Marks(int a) const {
	const Army* army = Find(a);
	return army == nullptr ? nullptr : &army->marks;
}

uint32_t Memory::RecordVersion(int a) const {
	const Army* army = Find(a);
	return army == nullptr ? 0 : army->recordVersion;
}

uint32_t Memory::MarkVersion(int a) const {
	const Army* army = Find(a);
	return army == nullptr ? 0 : army->markVersion;
}

MarkChange Memory::OnChange(int a, int u, const Change& c, const Units& units) {
	Army& army = armies[a];
	if (c.before == Seen::Sight) {
		const auto it = army.records.find(u);
		if (it != army.records.end() && !it->second.dead) {  // a reused id must not update a previous occupant's ghost
			Record& r = it->second;
			const UnitNow now = units.Unit(u);
			r.snapshot = now.exists;
			r.team = now.exists ? now.team : 0;
			r.health = now.exists ? now.health : 0.0f;
			r.maxHealth = now.exists ? now.maxHealth : 0.0f;
			r.build = now.exists ? now.build : 1.0f;
			++army.recordVersion;
		}
	}
	if (c.now != Seen::Sight) army.watched.erase(u);
	if (!c.track) return MarkChange::None;
	if (c.now == Seen::None && c.before != Seen::Nothing && c.before != Seen::None && c.markers) {
		army.marks[u] = Mark{c.x, c.z, c.frame};
		++army.markVersion;
		return MarkChange::Set;
	}
	if (c.now != Seen::None && army.marks.erase(u) != 0) {
		++army.markVersion;
		return MarkChange::Dropped;
	}
	return MarkChange::None;
}

void Memory::Watch(int a, int u, bool on) {
	if (on) armies[a].watched.insert(u);
	else if (const auto it = armies.find(a); it != armies.end()) it->second.watched.erase(u);
}

bool Memory::See(int a, int u, float x, float z, int def) {
	Army& army = armies[a];
	const auto it = army.records.find(u);
	const bool replaced = it != army.records.end() && it->second.dead;
	if (it != army.records.end()) {
		const Record& r = it->second;
		if (!r.dead && r.x == x && r.z == z && r.def == def) return false;
	}
	Record fresh;
	fresh.x = x;
	fresh.z = z;
	fresh.def = def;
	army.records[u] = fresh;
	++army.recordVersion;
	return replaced;
}

bool Memory::Reveal(int a, int u, const Units& units) {
	const UnitNow now = units.Unit(u);
	if (!now.exists || now.dead) return false;
	Army& army = armies[a];
	army.records[u] = Record{now.x, now.z, now.def, false, true, now.team, now.health, now.maxHealth, now.build};
	++army.recordVersion;
	return true;
}

void Memory::Structures(int a, std::span<const int> group, const Units& units, std::vector<int>* replaced) {
	const auto found = armies.find(a);
	if (found == armies.end()) return;
	std::set<int>& watched = found->second.watched;
	for (auto it = watched.begin(); it != watched.end();) {
		const int u = *it;
		const UnitNow now = units.Unit(u);
		if (!now.exists) {
			it = watched.erase(it);
			continue;
		}
		if (!In(group, now.allyTeam) && !now.dead) {
			const bool displaced = See(a, u, now.x, now.z, now.def);
			if (displaced && replaced != nullptr) replaced->push_back(u);
		}
		++it;
	}
}

void Memory::Sweep(int a, std::span<const int> group, int mod, int rem, bool dropDead, const Units& units,
                   std::vector<Candidate>& out) const {
	const Army* army = Find(a);
	if (army == nullptr) return;
	for (const auto& [u, r] : army->records) {
		if (mod > 0 && u % mod != rem) continue;
		const UnitNow now = units.Unit(u);
		// also a record whose unit is gone or now an ally's, though no destroy reached it
		const bool gone = !now.exists || In(group, now.allyTeam);
		// 02-059: a record whose unit is now an ally's is retired at once (sure), with or without the dead-ghost drop
		// 12-038: an ally allocated the id of a destroyed structure is no evidence about its old location.
		const bool allied = !r.dead && now.exists && In(group, now.allyTeam);
		// A live occupant (even of the same type) means the original death has finished.
		const bool retired = r.dead && dropDead && (!now.exists || !now.dead || now.def != r.def);
		if (r.dead || gone) out.push_back({u, retired || allied, r.x, r.z});
	}
}

void Memory::Drop(int a, int u) {
	const auto it = armies.find(a);
	if (it != armies.end() && it->second.records.erase(u) != 0) ++it->second.recordVersion;
}

void Memory::Suppress(int a, int u) {
	const auto it = armies.find(a);
	if (it == armies.end()) return;
	Army& army = it->second;
	army.watched.erase(u);
	const auto record = army.records.find(u);
	if (record != army.records.end() && !record->second.dead) {
		army.records.erase(record);
		++army.recordVersion;
	}
	if (army.marks.erase(u) != 0) ++army.markVersion;
}

void Memory::Died(int a, int u, bool sees) {
	const auto found = armies.find(a);
	if (found == armies.end()) return;
	Army& army = found->second;
	army.watched.erase(u);
	const auto it = army.records.find(u);
	// An existing dead record belongs to a previous occupant of this id. Confirm it at the remembered location.
	if (it == army.records.end() || it->second.dead) return;
	if (sees) army.records.erase(it);
	else it->second.dead = true;
	++army.recordVersion;
}

void Memory::Unwatch(int u) {
	for (auto& [a, army] : armies) army.watched.erase(u);
}

void Memory::Union(int a, int b, std::vector<Copied>& out) {
	if (a == b) return;
	Army& to = armies[a];                      // made first: a new army may move none of the others (a map)
	const Army* from = Find(b);
	if (from == nullptr) return;
	for (const auto& [u, r] : from->records) {
		if (!to.records.emplace(u, r).second) continue;
		out.push_back({u, r.dead});
		++to.recordVersion;
	}
}

void Memory::Expire(int frame, float fade, std::vector<Expired>& out) {
	for (auto& [a, army] : armies) {
		for (auto it = army.marks.begin(); it != army.marks.end();) {
			if (static_cast<float>(frame - it->second.frame) >= fade) {
				out.push_back({a, it->first});
				it = army.marks.erase(it);
				++army.markVersion;
			} else {
				++it;
			}
		}
	}
}

void Memory::Hash(SimHost::StateHash& h) const {
	for (const auto& [a, army] : armies) {
		h.Add(a);
		for (const auto& [u, r] : army.records) {
			h.Add(u);
			h.Add(r.x);
			h.Add(r.z);
			h.Add(r.def);
			h.Add(static_cast<int>(r.dead));
			h.Add(static_cast<int>(r.snapshot));
			h.Add(r.team);
			h.Add(r.health);
			h.Add(r.maxHealth);
			h.Add(r.build);
		}
		for (const auto& [u, m] : army.marks) {
			h.Add(u);
			h.Add(m.x);
			h.Add(m.z);
			h.Add(m.frame);
		}
		for (const int u : army.watched) h.Add(u);
	}
}

namespace {
	// DESIGN: the fewest bytes Save writes per army (id, two versions, three counts), record, marker and watched unit
	// KT1 lint: allow frame-literal RECORD_BYTES is a byte count (the fields one record writes), not frames
	constexpr size_t ARMY_BYTES = 24, RECORD_BYTES = 34, MARK_BYTES = 16, WATCHED_BYTES = 4;
}

void Memory::Save(Registry::Writer& out) const {
	out.U32(static_cast<uint32_t>(armies.size()));
	for (const auto& [a, army] : armies) {
		out.I32(a);
		out.U32(army.recordVersion);
		out.U32(army.markVersion);
		out.U32(static_cast<uint32_t>(army.records.size()));
		for (const auto& [u, r] : army.records) {
			out.I32(u);
			out.F32(r.x);
			out.F32(r.z);
			out.I32(r.def);
			out.Bool(r.dead);
			out.Bool(r.snapshot);
			out.I32(r.team);
			out.F32(r.health);
			out.F32(r.maxHealth);
			out.F32(r.build);
		}
		out.U32(static_cast<uint32_t>(army.marks.size()));
		for (const auto& [u, m] : army.marks) {
			out.I32(u);
			out.F32(m.x);
			out.F32(m.z);
			out.I32(m.frame);
		}
		out.U32(static_cast<uint32_t>(army.watched.size()));
		for (const int u : army.watched) out.I32(u);
	}
}

bool Memory::Load(Registry::Reader& in) {
	std::map<int, Army> got;
	const uint32_t na = in.U32();
	if (!in.Fits(na, ARMY_BYTES)) return false;
	for (uint32_t i = 0; i < na && in.Ok(); ++i) {
		const auto [at, isNew] = got.try_emplace(in.I32());
		if (!isNew) return false;
		Army& army = at->second;
		army.recordVersion = in.U32();
		army.markVersion = in.U32();
		const uint32_t nr = in.U32();
		if (!in.Fits(nr, RECORD_BYTES)) return false;
		for (uint32_t k = 0; k < nr && in.Ok(); ++k) {
			const int u = in.I32();
			Record r;
			r.x = in.F32();
			r.z = in.F32();
			r.def = in.I32();
			r.dead = in.Bool();
			r.snapshot = in.Bool();
			r.team = in.I32();
			r.health = in.F32();
			r.maxHealth = in.F32();
			r.build = in.F32();
			if (!army.records.emplace(u, r).second) return false;
		}
		const uint32_t nm = in.U32();
		if (!in.Fits(nm, MARK_BYTES)) return false;
		for (uint32_t k = 0; k < nm && in.Ok(); ++k) {
			const int u = in.I32();
			Mark m;
			m.x = in.F32();
			m.z = in.F32();
			m.frame = in.I32();
			if (!army.marks.emplace(u, m).second) return false;
		}
		const uint32_t nw = in.U32();
		if (!in.Fits(nw, WATCHED_BYTES)) return false;
		for (uint32_t k = 0; k < nw && in.Ok(); ++k)
			if (!army.watched.insert(in.I32()).second) return false;
	}
	if (!in.Ok()) return false;
	armies = std::move(got);
	return true;
}

} // namespace KT1::Core::IntelMemory
