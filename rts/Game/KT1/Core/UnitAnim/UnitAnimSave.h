/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the rule's part of a saved game (LUA-FREE H06 part 2). No engine include.
//
// The synced Lua VM is saved whole, Lua unit scripts included, so on load no script runs Create again and nothing calls
// Spring.KT1.UnitAnim.Add: the scripts still hold X.engine = true, GG.KT1AnimSize and GG.KT1AnimBack for their units. The
// rule's own table must therefore come back as it was: every registered unit (ascending id) with its whole UnitState, and
// the rule-wide values a tick reads (whether the Lua drives the ticks, the Lua's last tick length and unit count, the tick
// counter of the count line, the effect events not yet pulled).
// Not kept: the config (read again from the game's files before Start), unit slots that are not registered (unreachable),
// and a registered id whose unit is gone since the last tick (the adapter leaves it out: the next tick would drop it, and
// only the count line, a log, still counted it). Piece numbers are kept as given (the engine checks each one it is handed).
// Load refuses an id out of range or out of order, a per-piece list whose length does not match its pieces, an enum out of
// range, and an event list that is not whole events or is over the cap. The adapter refuses an id with no unit.

#ifndef KT1_CORE_UNITANIM_UNITANIMSAVE_H
#define KT1_CORE_UNITANIM_UNITANIMSAVE_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"
#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Core/UnitAnim/Link.h"
#include "Game/KT1/Core/UnitAnim/Ram.h"
#include "Game/KT1/Core/UnitAnim/Stage.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/UnitAnim/Work.h"

namespace KT1::Core::UnitAnim {

constexpr uint32_t MIN_REGISTRY_SAVE_VERSION = 6;   // DESIGN: oldest released UnitAnim format covered by the registry migration
constexpr uint32_t SAVE_VERSION = 11;   // DESIGN: bump when what UnitAnimSave writes changes (2: the ram and radar looks, 3: the link looks, 4: the build stages, 5: the function parts, 6: the work block, 7: ram wake ownership, 8: radar wake ownership, LUA-FREE S36; 9: the foot-plant rolls plantHip/kneeAng, 03-051; 10: the transform pose fields in the unit record, MOV-009; 11: each door's own open time, anim-open-clips)
// the fewest bytes one saved unit takes (its id and a record with every list empty is far more): a bound for Reader::Fits
constexpr size_t MIN_UNIT_BYTES = 4 + 100 + 2 * 4;   // DESIGN: an I32 id, a lower bound of the record, and the two plant lists' counts

struct Saved {
	bool luaDriven = false;     // Spring.KT1.UnitAnim.Run has been called: the rule's own GameFrame does not tick
	int32_t tickMs = 100;       // DESIGN: the 100 ms tick (pm_tick.lua): the last tick length Run gave
	int32_t unitCount = 0;      // the last unit count Run gave (the idle back-off reads it)
	int64_t ticks = 0;          // ticks run this game (the count line)
	std::vector<float> events;  // effect events not yet pulled (EVENT_SIZE numbers each)
	std::vector<int32_t> ids;   // registered unit ids, ascending
	std::vector<UnitState> units;   // by position in ids
	std::vector<int32_t> ramIds;    // units with a native ram look (pm/ram.lua, S36), ascending
	std::vector<RamSaved> rams;     // by position in ramIds
	std::vector<int32_t> radarIds;  // units with a native radar look (pm/radar.lua, S36), ascending
	std::vector<RadarSaved> radars;   // by position in radarIds
	std::vector<int32_t> linkIds;   // units with a native link look (pm/link.lua, S36), ascending
	std::vector<LinkSaved> links;   // by position in linkIds
	std::vector<int32_t> stageIds;   // units with native build stages (pm/work.lua StageUpdate, S36), ascending
	std::vector<StageSaved> stages;   // by position in stageIds
	std::vector<int32_t> funcIds;   // units with native function parts (pm/work.lua ANM-004, S36), ascending
	std::vector<FuncSaved> funcs;   // by position in funcIds
	std::vector<int32_t> workIds;   // units with a native work block (pm/work.lua ANM-003, S36), ascending
	std::vector<WorkSaved> works;   // by position in workIds
};

void Save(const Saved& s, Registry::Writer& out);
// idLimit: the unit id limit of this game (ids are below it); s is left empty when false
// version 1 (before S36) has no ram or radar looks; versions before 10 have no transform pose fields in the unit record
bool Load(Saved& s, Registry::Reader& in, int32_t idLimit, uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::UnitAnim

#endif
