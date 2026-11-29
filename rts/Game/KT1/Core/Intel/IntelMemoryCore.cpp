/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: intel memory (IntelMemoryCore.h).

#include "IntelMemoryCore.h"

#include <algorithm>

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
		if (it != army.records.end()) {                    // out of sight: the record keeps owner and health as last seen
			Record& r = it->second;
			const UnitNow now = units.Unit(u);
			r.snapshot = now.exists;
			r.team = now.exists ? now.team : 0;
			r.health = now.exists ? now.health : 0.0f;
			r.maxHealth = now.exists ? now.maxHealth : 0.0f;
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

void Memory::See(int a, int u, float x, float z, int def) {
	Army& army = armies[a];
	const auto it = army.records.find(u);
	if (it != army.records.end()) {
		const Record& r = it->second;
		if (!r.dead && r.x == x && r.z == z && r.def == def) return;
	}
	Record fresh;
	fresh.x = x;
	fresh.z = z;
	fresh.def = def;
	army.records[u] = fresh;
	++army.recordVersion;
}

void Memory::Structures(int a, std::span<const int> group, const Units& units) {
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
		if (!In(group, now.allyTeam) && !now.dead) See(a, u, now.x, now.z, now.def);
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
		if (r.dead || gone) out.push_back({u, r.dead && dropDead && !now.exists, r.x, r.z});
	}
}

void Memory::Drop(int a, int u) {
	const auto it = armies.find(a);
	if (it != armies.end() && it->second.records.erase(u) != 0) ++it->second.recordVersion;
}

void Memory::Died(int a, int u, bool sees) {
	const auto found = armies.find(a);
	if (found == armies.end()) return;
	Army& army = found->second;
	army.watched.erase(u);
	const auto it = army.records.find(u);
	if (it == army.records.end()) return;
	if (sees) army.records.erase(it);
	else if (!it->second.dead) it->second.dead = true;
	else return;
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

} // namespace KT1::Core::IntelMemory
