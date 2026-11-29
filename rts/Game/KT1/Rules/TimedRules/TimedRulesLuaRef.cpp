/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: the synced Lua a hook ref belongs to (Game/KT1/Rules/TimedRules/TimedRulesLuaRef.h).

#include "Game/KT1/Rules/TimedRules/TimedRulesLuaRef.h"

#include "Lua/LuaGaia.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRules.h"

namespace KT1::TimedRules {

uint8_t LuaHandleOf(lua_State* L) {
	const CLuaHandle* h = CLuaHandle::GetHandle(L);
	if (luaRules != nullptr && h == &luaRules->syncedLuaHandle) return 1;
	if (luaGaia != nullptr && h == &luaGaia->syncedLuaHandle) return 2;   // DESIGN: TimedHooks::handle
	return 0;
}

lua_State* SyncedLua(uint8_t handle) {
	const CSplitLuaHandle* h = handle == 1 ? static_cast<const CSplitLuaHandle*>(luaRules)
		: handle == 2 ? static_cast<const CSplitLuaHandle*>(luaGaia) : nullptr;   // DESIGN: TimedHooks::handle
	return (h != nullptr && h->syncedLuaHandle.IsValid()) ? h->syncedLuaHandle.GetLuaState() : nullptr;
}

} // namespace KT1::TimedRules
