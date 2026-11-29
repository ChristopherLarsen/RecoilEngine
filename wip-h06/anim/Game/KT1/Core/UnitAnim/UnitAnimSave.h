/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the rule's part of a saved game (LUA-FREE H06 part 2). No engine include.
//
// The synced Lua VM is saved whole, Lua unit scripts included, so on load no script runs Create again and nothing calls
// Spring.KT1.UnitAnim.Add: the scripts still hold X.engine = true, GG.KT1AnimSize and GG.KT1AnimBack for their units. The
// rule's own table must therefore come back as it was: every registered unit (ascending id) with its whole UnitState, and
// the rule-wide values a tick reads (whether the Lua drives the ticks, the Lua's last tick length and unit count, the tick
// counter of the count line, the effect events not yet pulled).
// Not kept: the config (read again from the game's files before Start), and unit slots that are not registered (unreachable).
// Load refuses an id out of range or out of order, a per-piece list whose length does not match its pieces, an enum out of
// range, and an event list that is not whole events or is over the cap. The adapter refuses an id with no unit.

#ifndef KT1_CORE_UNITANIM_UNITANIMSAVE_H
#define KT1_CORE_UNITANIM_UNITANIMSAVE_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"

namespace KT1::Core::UnitAnim {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what UnitAnimSave writes changes

struct Saved {
	bool luaDriven = false;     // Spring.KT1.UnitAnim.Run has been called: the rule's own GameFrame does not tick
	int32_t tickMs = 100;       // DESIGN: the 100 ms tick (pm_tick.lua): the last tick length Run gave
	int32_t unitCount = 0;      // the last unit count Run gave (the idle back-off reads it)
	int64_t ticks = 0;          // ticks run this game (the count line)
	std::vector<float> events;  // effect events not yet pulled (EVENT_SIZE numbers each)
	std::vector<int32_t> ids;   // registered unit ids, ascending
	std::vector<UnitState> units;   // by position in ids
};

void Save(const Saved& s, Registry::Writer& out);
// idLimit: the unit id limit of this game (ids are below it); s is left empty when false
bool Load(Saved& s, Registry::Reader& in, int32_t idLimit);

} // namespace KT1::Core::UnitAnim

#endif
