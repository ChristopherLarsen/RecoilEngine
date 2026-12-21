/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: what a saved game keeps of system Damage (LUA-FREE H06 part 2). No engine include.
//
// Kept, in this order:
//   DamageState (DamageState.h)  the hurt index in slot order with each slot's lastHit and lastKill; the shot memories,
//                                split parents and split children (ascending projectile id); the damage-over-time and
//                                pattern pulses (schedule order); splits.
//   BlastState (BlastState.h)    the marked index in slot order with each slot's crashingSince, airFall, crashKill,
//                                crashContact and noBlast; the falling list (ascending); the queued beats and worked-out
//                                falls (queue order); lastBlast; the log; keepLog; work.
//   AdapterSave                  what the rule's adapter keeps between steps and what the saved Lua handed it once and
//                                will not hand again after a load: Drive(), the Hooks registry refs, BlastLog(on); the
//                                unit defs at death (deadDef) and the split counter.
// Not kept: inDot, inSplash, inStage (set and cleared inside one call; Load leaves them false); defs, params, the
// armour table and blast defs (made again at Start from the same defs and config).
// Load needs states made by Init with the same unit limit, and refuses another, a record out of range, a list out of
// order and a cut chunk.

#ifndef KT1_CORE_DAMAGE_SAVE_H
#define KT1_CORE_DAMAGE_SAVE_H

#include <cstdint>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Damage/BlastState.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Damage {

constexpr uint32_t SAVE_VERSION = 6;   // DESIGN: bump when what DamageSave writes changes (4: a child's share, 07-061; 5: a parent's seenStep, 07-019; 6: a later stage's HitEnd)
constexpr int HOOK_COUNT = 14;         // DESIGN: the Lua hooks Spring.KT1.Damage.Hooks takes (DamageWorld.h LuaHooks)

struct AdapterSave {
	bool driven = false;                // Spring.KT1.Damage.Drive() was called
	bool luaLog = false;                // Spring.KT1.Damage.BlastLog(true)
	bool hooked = false;                // Hooks was called: the refs are the synced Lua registry's
	int32_t hooks[HOOK_COUNT] = {};     // registry refs in LuaHooks' order (LUA_NOREF: absent)
	std::vector<std::pair<int32_t, int32_t>> deadDef;   // (unit, its def at death), ascending unit
	int32_t asked = 0;                  // children asked for since the last parent was removed
};

// the id ranges a load accepts
struct SaveLimits {
	int32_t maxUnits = 0;
	int32_t weaponDefs = 0;
	int32_t unitDefs = 0;
};

void SaveDamage(const DamageState& state, Registry::Writer& out);
bool LoadDamage(DamageState& state, Registry::Reader& in, const SaveLimits& limits);   // state: fresh from Init
void SaveBlast(const BlastState& state, Registry::Writer& out);
bool LoadBlast(BlastState& state, Registry::Reader& in, const SaveLimits& limits);     // state: fresh from Init
void SaveAdapter(const AdapterSave& adapter, Registry::Writer& out);
bool LoadAdapter(AdapterSave& adapter, Registry::Reader& in, const SaveLimits& limits);

// the whole chunk: damage, blast, adapter
void SaveAll(const DamageState& damage, const BlastState& blast, const AdapterSave& adapter, Registry::Writer& out);
bool LoadAll(DamageState& damage, BlastState& blast, AdapterSave& adapter, Registry::Reader& in, const SaveLimits& limits);

} // namespace KT1::Core::Damage

#endif
