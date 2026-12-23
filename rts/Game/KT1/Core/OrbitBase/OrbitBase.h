/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrbitBase core (port leaf 12-065): a base that keeps one child unit (the satellite). No engine include.
//
// The base holds at most one child. Its first one is a gift: it is there, finished and free, as the base is. After that,
// with none it orders one built (when idle); the child it builds is its
// own. A satellite ordered by hand is refused while one exists or is already ordered. The base's death kills the child; the base given to another army takes the child with it.

#ifndef KT1_CORE_ORBIT_BASE_H
#define KT1_CORE_ORBIT_BASE_H

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::OrbitBase {

constexpr uint32_t SAVE_VERSION = 2;       // DESIGN: bump when what State::Save writes changes (2: State.doomed and State.handed)
constexpr uint32_t PAIRS_SAVE_VERSION = 1;   // DESIGN: the pairs alone; still read
constexpr int32_t NONE = -1;

struct State {
	std::map<int32_t, int32_t> child;   // base unit id -> its child (NONE: none); ordered: determinism
	// Bases die and change hands after the rule's step; their children follow at the next one: a save between the two holds them
	std::vector<int32_t> doomed;                      // children whose base died
	std::vector<std::pair<int32_t, int32_t>> handed;  // (child, new army) of a base that was given away

	// a finished base not seen before gets its first child free. PARITY: XEB2402_Script.lua:12-15, 51-60, 80-95
	bool First(int32_t base) const { return child.count(base) == 0; }
	// whether the base should order a new child now: a replacement
	bool Wants(int32_t base, bool childAlive, bool idle) {
		int32_t& c = child.try_emplace(base, NONE).first->second;
		if (!childAlive) c = NONE;
		return c == NONE && idle;
	}
	// a satellite order given by hand: refused while the base has a living satellite or one already ordered (queued or in
	// the build); `ordered` counts the base's queued and current satellite orders
	bool RefusesManual(int32_t base, bool childAlive, int ordered, bool multiple = false) const {
		return multiple || childAlive || ordered > 0 || Of(base) != NONE;
	}
	// A child id is only valid until that unit is removed. A new unit may reuse it before the next poll.
	void Unlink(int32_t unit) {
		for (auto& entry : child) if (entry.second == unit) entry.second = NONE;
	}
	// the unit itself is removed: nothing waits for it either
	void Removed(int32_t unit) {
		Unlink(unit);
		std::erase(doomed, unit);
		std::erase_if(handed, [unit](const auto& p) { return p.first == unit; });
	}
	void Adopt(int32_t base, int32_t unit) { child[base] = unit; }
	// the base is gone: its child (NONE: none)
	int32_t Gone(int32_t base) {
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
		if (version == PAIRS_SAVE_VERSION) return r.Ok();
		const uint32_t d = r.U32();
		if (!r.Ok() || !r.Fits(d, 4)) return false;   // DESIGN: one id is 4 bytes
		doomed.resize(d);
		for (int32_t& c : doomed) c = r.I32();
		const uint32_t h = r.U32();
		if (!r.Ok() || !r.Fits(h, 8)) return false;
		handed.resize(h);
		for (auto& [c, team] : handed) { c = r.I32(); team = r.I32(); }
		return r.Ok();
	}
};

} // namespace KT1::Core::OrbitBase

#endif
