/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Damage: its part of a saved game (LUA-FREE H06 part 2), the adapter's side, split from KT1Damage.cpp (the
// file-size limit). Included by KT1Damage.cpp only. Core: Core/Damage/DamageSave.h, which lists what is kept.
//
// A loaded game's synced Lua is the saved Lua state, restored: its load code does not run again, so what it handed over
// once (Drive, Hooks, BlastLog) comes from the save. The gadgets' load-time calls on a load reach a fresh Lua state that
// the restore then closes: Load drops what they set. The hook refs are the saved registry's, which the restored state
// holds as it was; they are called in LuaRules' synced state after the load.
// Rebuilt at Start and not saved: config, params, defs, armour, blast defs and params, the truce end (mod option),
// world.blastType, blastWeaponDef, burstLift, falling (points at blast.falling). Check mode is refused (KT1Damage.cpp):
// its comparison state (world.seq, spawning, the Lua's own pass) is not saved.

#ifndef KT1_RULES_DAMAGE_SAVE_ADAPTER_H
#define KT1_RULES_DAMAGE_SAVE_ADAPTER_H

#include "Game/KT1/Core/Damage/DamageSave.h"
#include "Game/KT1/Rules/Damage/DamageWorld.h"
#include "Lua/LuaRules.h"

namespace KT1::DamageWorldImpl {

static_assert(sizeof(HOOK_ORDER) / sizeof(HOOK_ORDER[0]) == static_cast<size_t>(HOOK_COUNT), "DamageSave.h HOOK_COUNT");

// LuaRules' synced state now; nullptr when there is none
inline lua_State* RulesState() { return luaRules != nullptr ? luaRules->syncedLuaHandle.GetLuaState() : nullptr; }

// what the adapter keeps between steps and what the Lua handed it once
inline AdapterSave AdapterOf(bool driven, const EngineWorld& world) {
	AdapterSave a;
	a.driven = driven;
	a.luaLog = world.luaLog;
	const LuaHooks& h = world.hooks;
	a.hooked = h.L != nullptr && h.L == RulesState();
	if (h.L != nullptr && !a.hooked) LOG_L(L_WARNING, "[KT1] %s: save: the Lua hooks are not LuaRules' synced state; not kept", NAME);
	for (int i = 0; i < HOOK_COUNT; ++i) a.hooks[i] = a.hooked ? h.*HOOK_ORDER[i] : LUA_NOREF;
	a.deadDef.assign(world.deadDef.begin(), world.deadDef.end());   // std::map: ascending unit
	a.asked = world.asked;
	return a;
}

// the saved hooks over LuaRules' synced state after the load; false when a saved ref is not a function there
inline bool RestoreHooks(const AdapterSave& a, LuaHooks& out) {
	out = LuaHooks{};                                // the load-time Hooks call reached a state that is closed now
	if (!a.hooked) return true;
	lua_State* L = RulesState();
	if (L == nullptr) return false;
	LuaHooks h;
	h.L = L;
	for (int i = 0; i < HOOK_COUNT; ++i) {
		const int ref = a.hooks[i];
		if (ref != LUA_NOREF) {
			if (ref <= 0) return false;
			lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
			const bool fn = lua_isfunction(L, -1);
			lua_pop(L, 1);
			if (!fn) return false;
		}
		h.*HOOK_ORDER[i] = ref;
	}
	out = h;
	return true;
}

// the chunk into fresh states and the world; on refusal nothing loaded stays
inline bool LoadRule(Core::Registry::Reader& in, const DamageDefs& defs, DamageState& state, BlastState& blast, AdapterSave& a,
	EngineWorld& world) {
	state.Init(MAX_UNITS);                           // nothing from before the load stays
	blast.Init(MAX_UNITS);
	const SaveLimits limits{MAX_UNITS, static_cast<int32_t>(defs.weapons.size()), static_cast<int32_t>(defs.units.size())};
	if (!LoadAll(state, blast, a, in, limits) || !RestoreHooks(a, world.hooks)) {
		state.Init(MAX_UNITS);
		blast.Init(MAX_UNITS);
		blast.keepLog = false;
		world.hooks = LuaHooks{};
		return false;
	}
	world.luaLog = a.luaLog;
	world.deadDef.clear();
	for (const auto& [unit, def] : a.deadDef) world.deadDef.emplace(unit, def);
	world.asked = a.asked;
	world.seq.clear();                               // check only (refused); a new step clears it anyway
	world.seqFrame = -1;
	world.falling = &blast.falling;
	LOG("[KT1] %s: load: %d hit record(s), %d marked unit(s), %d dot and %d pattern pulse(s), %d split parent(s), %d child(ren)",
	    NAME, state.hurt.Size(), blast.marked.Size(), static_cast<int>(state.dots.size()), static_cast<int>(state.stages.size()),
	    static_cast<int>(state.parents.size()), static_cast<int>(state.children.size()));
	return true;
}

} // namespace KT1::DamageWorldImpl

#endif
