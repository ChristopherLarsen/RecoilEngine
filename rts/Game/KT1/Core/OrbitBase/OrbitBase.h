/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrbitBase core (port leaf 12-065): a base that keeps one child unit (the satellite). No engine include.
//
// The base holds at most one child. Its first one is a gift: it is there, finished and free, as the base is. After that,
// each one it loses is ordered again once (when idle), so the player can cancel it; the child it builds is its
// own. A satellite leaves only when its base has opened. A satellite ordered by hand is refused while one exists or is already ordered. The base's death kills the child; the base given to another army takes the child with it.

#ifndef KT1_CORE_ORBIT_BASE_H
#define KT1_CORE_ORBIT_BASE_H

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::OrbitBase {

constexpr uint32_t SAVE_VERSION = 3;       // DESIGN: bump when what State::Save writes changes (2: State.doomed and State.handed; 3: owed, making, opens, held)
constexpr uint32_t PAIRS_SAVE_VERSION = 1;   // DESIGN: the pairs alone; still read
constexpr int32_t NONE = -1;
// PARITY: XEB2402_Script.lua:33-62, 78-95: the arms open, a satellite is there, the cage opens, it leaves. The clips' lengths at rate 1 (retail units.scd
// XEB2402_aopen.sca, XEB2402_aopen01.sca)
constexpr float ARMS_S = 3.3333f, CAGE_S = 1.6667f;

// what the base's hatch and arm do. OPEN: the hatch is open; CLEAR: the arm is out of the way too, the satellite is there or just leaving
enum class Way { SHUT, OPEN, CLEAR };
// a satellite this near its base, elmos, has not left yet
constexpr float NEAR_UP = 45.0f, NEAR_ASIDE = 30.0f;   // DESIGN: over the top of the tallest base, and its half width and a little

struct State {
	std::map<int32_t, int32_t> child;   // base unit id -> its child (NONE: none); ordered: determinism
	// Bases die and change hands after the rule's step; their children follow at the next one: a save between the two holds them
	std::vector<int32_t> doomed;                      // children whose base died
	std::vector<std::pair<int32_t, int32_t>> handed;  // (child, new army) of a base that was given away

	std::set<int32_t> owed;             // bases that lost a finished child: one order each. PARITY: XEA0002_script.lua:24-28, 46-51
	std::set<int32_t> making;           // bases whose child is still in the build: one cancelled is not ordered again
	std::map<int32_t, int32_t> opens;   // base -> the step its first child is there
	std::map<int32_t, int32_t> held;    // base -> the step its child may leave

	// a finished base not seen before gets its first child free. PARITY: XEB2402_Script.lua:12-15, 51-60, 80-95
	bool First(int32_t base) const { return child.count(base) == 0; }
	// whether the base should order a new child now: a replacement
	bool Wants(int32_t base, bool childAlive, bool idle) {
		int32_t& c = child.try_emplace(base, NONE).first->second;
		if (!childAlive && c != NONE) Lose(base, c);
		return c == NONE && idle && owed.erase(base) != 0;
	}
	void Lose(int32_t base, int32_t& c) {
		c = NONE;
		if (making.erase(base) == 0) owed.insert(base);
		held.erase(base);
	}
	// the free child's step: the first call opens the base
	bool Opened(int32_t base, int32_t step, int32_t arms) {
		const auto it = opens.try_emplace(base, step + arms).first;
		if (step < it->second) return false;
		return true;
	}
	// the child in the build is finished: it waits for the base to open. True once
	bool Finished(int32_t base, int32_t step, int32_t opening) {
		if (making.erase(base) == 0) return false;
		held[base] = step + opening;
		return true;
	}
	// the held child may leave now. True once
	bool Leaves(int32_t base, int32_t step) {
		const auto it = held.find(base);
		if (it == held.end() || step < it->second) return false;
		held.erase(it);
		return true;
	}
	// `near`: the finished child is at the base
	Way WayOf(int32_t base, bool near) const {
		if (making.count(base) != 0 || opens.count(base) != 0) return Way::OPEN;
		return near || held.count(base) != 0 ? Way::CLEAR : Way::SHUT;
	}
	// a satellite order given by hand: refused while the base has a living satellite or one already ordered (queued or in
	// the build); `ordered` counts the base's queued and current satellite orders
	bool RefusesManual(int32_t base, bool childAlive, int ordered, bool multiple = false) const {
		return multiple || childAlive || ordered > 0 || Of(base) != NONE || opens.count(base) != 0;   // PARITY: XEB2402_Script.lua:106-118
	}
	// A child id is only valid until that unit is removed. A new unit may reuse it before the next poll.
	void Unlink(int32_t unit) {
		for (auto& entry : child) if (entry.second == unit) Lose(entry.first, entry.second);
	}
	// the unit itself is removed: nothing waits for it either
	void Removed(int32_t unit) {
		Unlink(unit);
		std::erase(doomed, unit);
		std::erase_if(handed, [unit](const auto& p) { return p.first == unit; });
	}
	void Adopt(int32_t base, int32_t unit, bool built = false) {
		const auto [it, fresh] = child.try_emplace(base, NONE);
		if (built && it->second != unit) making.insert(base);
		it->second = unit;
		owed.erase(base);
		opens.erase(base);
	}
	// the base is gone: its child (NONE: none)
	int32_t Gone(int32_t base) {
		owed.erase(base); making.erase(base); opens.erase(base); held.erase(base);
		const auto it = child.find(base);
		if (it == child.end()) return NONE;
		const int32_t c = it->second;
		child.erase(it);
		return c;
	}
	int32_t Of(int32_t base) const { const auto it = child.find(base); return it == child.end() ? NONE : it->second; }

	void Save(Registry::Writer& w) const {
		w.U32(static_cast<uint32_t>(child.size()));
		for (const auto& [b, c] : child) { w.I32(b); w.I32(c); }
		w.U32(static_cast<uint32_t>(doomed.size()));
		for (const int32_t c : doomed) w.I32(c);
		w.U32(static_cast<uint32_t>(handed.size()));
		for (const auto& [c, team] : handed) { w.I32(c); w.I32(team); }
		for (const auto* set : {&owed, &making}) {
			w.U32(static_cast<uint32_t>(set->size()));
			for (const int32_t b : *set) w.I32(b);
		}
		for (const auto* map : {&opens, &held}) {
			w.U32(static_cast<uint32_t>(map->size()));
			for (const auto& [b, step] : *map) { w.I32(b); w.I32(step); }
		}
	}
	bool Load(Registry::Reader& r, uint32_t version = SAVE_VERSION) {
		if (version < PAIRS_SAVE_VERSION || version > SAVE_VERSION) return false;
		child.clear();
		const uint32_t n = r.U32();
		if (!r.Ok() || !r.Fits(n, 8)) return false;   // DESIGN: one pair is 8 bytes
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t b = r.I32(), c = r.I32();
			if (!r.Ok() || child.count(b) != 0) return false;
			child[b] = c;
		}
		doomed.clear();
		handed.clear();
		owed.clear(); making.clear(); opens.clear(); held.clear();
		if (version < SAVE_VERSION) for (const auto& [b, c] : child) if (c == NONE) owed.insert(b);   // an older save ordered whenever it had none
		if (version == PAIRS_SAVE_VERSION) return r.Ok();
		const uint32_t d = r.U32();
		if (!r.Ok() || !r.Fits(d, 4)) return false;   // DESIGN: one id is 4 bytes
		doomed.resize(d);
		for (int32_t& c : doomed) c = r.I32();
		const uint32_t h = r.U32();
		if (!r.Ok() || !r.Fits(h, 8)) return false;
		handed.resize(h);
		for (auto& [c, team] : handed) { c = r.I32(); team = r.I32(); }
		if (version < SAVE_VERSION) return r.Ok();
		for (auto* set : {&owed, &making}) {
			const uint32_t k = r.U32();
			if (!r.Ok() || !r.Fits(k, 4)) return false;
			for (uint32_t i = 0; i < k; ++i) set->insert(r.I32());
		}
		for (auto* map : {&opens, &held}) {
			const uint32_t k = r.U32();
			if (!r.Ok() || !r.Fits(k, 8)) return false;
			for (uint32_t i = 0; i < k; ++i) { const int32_t b = r.I32(); (*map)[b] = r.I32(); }
		}
		return r.Ok();
	}
};

} // namespace KT1::Core::OrbitBase

#endif
