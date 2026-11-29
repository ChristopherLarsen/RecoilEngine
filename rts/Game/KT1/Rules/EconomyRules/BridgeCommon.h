/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: what its bridge files share (EconomyRulesBridge.h).
#ifndef KT1_RULES_ECONOMY_RULES_BRIDGE_COMMON_H
#define KT1_RULES_ECONOMY_RULES_BRIDGE_COMMON_H

#include "EconomyRulesSystem.h"
#include "Lua/LuaHandle.h"
#include "LuaInclude.h"
#include "Lua/LuaUtils.h"

namespace KT1::EconomyRules {

// the running system, for synced Lua
inline System* Caller(lua_State* L) { return CLuaHandle::GetHandleSynced(L) ? Running() : nullptr; }

// the table's field, which must be a number
inline float NumberField(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	if (!lua_isnumber(L, -1)) luaL_error(L, "Spring.KT1.EconomyRules: %s is not a number", name);
	const float value = lua_tofloat(L, -1);
	lua_pop(L, 1);
	return value;
}

inline bool TrueField(lua_State* L, int at, const char* name) {
	lua_getfield(L, at, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

} // namespace KT1::EconomyRules

#endif
