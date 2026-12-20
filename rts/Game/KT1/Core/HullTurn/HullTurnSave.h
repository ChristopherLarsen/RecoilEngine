/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HullTurn core: what a saved game keeps (LUA-FREE H06 pattern). No engine include.
//
// Saved: each tracked unit in ascending id with its def and its turning and free flags, the gadget-wide switchOK, and
// whether cmb_hullturn calls Step (a loaded game's Lua does not say it again). Not saved: the def specs and params, and
// the kind of each unit's move type (read from the loaded unit).

#ifndef KT1_CORE_HULL_TURN_SAVE_H
#define KT1_CORE_HULL_TURN_SAVE_H

#include <vector>

#include "Game/KT1/Core/HullTurn/HullTurnCore.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::HullTurn {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what SaveHullTurn writes changes (2: slavedTurn; 1 still loads)

struct SavedUnit {
	int32_t id = 0;
	int32_t def = 0;
	UnitState s;
};

struct Saved {
	std::vector<SavedUnit> units;   // ascending id
	Shared shared;
	bool luaSteps = false;
};

inline void SaveHullTurn(const Saved& s, Registry::Writer& w) {
	w.Bool(s.luaSteps);
	w.Bool(s.shared.switchOK);
	Registry::PutCount(w, s.units.size());
	for (const SavedUnit& u : s.units) { w.I32(u.id); w.I32(u.def); w.Bool(u.s.turning); w.Bool(u.s.free); w.Bool(u.s.slavedTurn); }
}

// has: by def id, the defs the rule tracks. Refuses ids out of range or order and other defs.
inline bool LoadHullTurn(Saved& s, size_t maxUnits, const std::vector<uint8_t>& has, Registry::Reader& r, uint32_t version = SAVE_VERSION) {
	s = {};
	s.luaSteps = r.Bool();
	s.shared.switchOK = r.Bool();
	return Registry::GetIds(r, [&](int32_t id) {
		SavedUnit u;
		u.id = id;
		u.def = r.I32();
		u.s.turning = r.Bool();
		u.s.free = r.Bool();
		if (version >= 2) u.s.slavedTurn = r.Bool();
		s.units.push_back(u);
		return r.Ok() && Registry::InRange(id, maxUnits) && Registry::InRange(u.def, has.size()) && has[u.def] != 0;
	});
}

} // namespace KT1::Core::HullTurn

#endif
