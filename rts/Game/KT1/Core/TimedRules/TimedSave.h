/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: what a saved game keeps of the timed rows (LUA-FREE H06 part 2). No engine include.
//
// Kept (TimedState): the unit limit and the row ids (both checked: the save's slots are by row), every unit in the
// dense index in slot order with its row slots (state, due), its charge slots (used, started, charging, drawn,
// pending, sent, weapon def, energy, speed) and stunEnabled (a slot or charge slot at its blank value is written as a bit only);
// crushers, charging, footfallers and treadCrushers; the stun pulse (save 4): pulsers, the ready and protected steps
// of the units that have one, and the growing pulses; each footfaller's last position, travel and side and each tread
// crusher's due step (save 5: an older save has none, and RunFootfall and RunTreadCrush seed them); the due wheel's last taken
// step; lookStep and lookCount; stunLog, shotLog and keepShots.
// The due wheel's entries are not written: every live row slot (state not 0) has its own entry at max(due, last
// taken + 1), which Load schedules again; the other entries (a row armed again later, a cleared row, a dead unit) are
// skipped when they come out, so they change nothing.
// Kept by the rule (TimedHooks): what the glue Lua handed once at its load and does not hand again after a load:
// Drive() and the Hooks() registry refs, with the Lua handle that made them.
// Not kept: the row ids and effects (Init, from the config), the defs and params (Start).
// Load needs a state made by Init with the same unit limit and config rows, and the defs of this run.

#ifndef KT1_CORE_TIMED_SAVE_H
#define KT1_CORE_TIMED_SAVE_H

#include <cstdint>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/TimedRules/TimedState.h"

namespace KT1::Core::TimedRules {

constexpr uint32_t SAVE_VERSION = 8;   // DESIGN: bump when what TimedSave writes changes (2: the footfallers list; 3: the treadCrushers list;
                                       // 4: the stun pulse; 5: the footfall and tread timers; 6: a charge's energy and speed;
                                       // 7: the energy the next stun pulse needs; 8: what a charge's running tick lacks)
constexpr uint32_t LEGACY_VERSION = 3; // DESIGN: the oldest still loaded (no stun pulse, no footfall and tread timers)

// the rule's part: what the glue Lua handed once (Spring.KT1.TimedRules.Drive and Hooks)
struct TimedHooks {
	bool driven = false;
	uint8_t handle = 0;                  // the Lua that made the refs: 0 none, 1 LuaRules, 2 LuaGaia
	int32_t energyRequest = -2;          // registry refs; -2 (LUA_NOREF): none
	int32_t look = -2;
};

void SaveHooks(const TimedHooks& hooks, Registry::Writer& out);
bool LoadHooks(TimedHooks& hooks, Registry::Reader& in);

void Save(const TimedState& state, Registry::Writer& out);
// false (refused) on another unit limit or row list, a bad id, a charge slot whose weapon def this run has not charged,
// or a cut chunk. Whatever was in `state` before is gone either way.
bool Load(TimedState& state, const TimedContext& context, Registry::Reader& in, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::TimedRules

#endif
