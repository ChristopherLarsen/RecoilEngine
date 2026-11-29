/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: the synced Lua a hook ref belongs to (Game/KT1/Rules/TimedRules/TimedRulesLuaRef.h).

#include "Game/KT1/Rules/TimedRules/TimedRulesLuaRef.h"

#include "Lua/LuaGaia.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRules.h"

namespace KT1::TimedRules {

uint8_t LuaHandleOf(lua_State* L) {
	// by the handle's own name, not the luaRules/luaGaia globals: a gadget's Initialize runs inside the handle's
	// constructor, before the global is set, and a ref made there must still name its Lua in a save
	if (L == nullptr || !CLuaHandle::GetHandleSynced(L)) return 0;
	const CLuaHandle* h = CLuaHandle::GetHandle(L);
	if (h == nullptr) return 0;
	if (h->GetName() == "LuaRules") return 1;
	if (h->GetName() == "LuaGaia") return 2;   // DESIGN: TimedHooks::handle
	return 0;
}

lua_State* SyncedLua(uint8_t handle) {
	const CSplitLuaHandle* h = handle == 1 ? static_cast<const CSplitLuaHandle*>(luaRules)
		: handle == 2 ? static_cast<const CSplitLuaHandle*>(luaGaia) : nullptr;   // DESIGN: TimedHooks::handle
	return (h != nullptr && h->syncedLuaHandle.IsValid()) ? h->syncedLuaHandle.GetLuaState() : nullptr;
}

} // namespace KT1::TimedRules
