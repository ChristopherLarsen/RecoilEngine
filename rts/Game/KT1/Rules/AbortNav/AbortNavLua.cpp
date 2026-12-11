/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AbortNav: Spring.KT1.AbortNav, synced callers only (the sim AbortNavigation).
//   AbortNav(units [, player]) -> aborted     the player's request, as the kt1_abortnav message has it
//   Frame(f)                                  the automatic transport drop

#include <string>
#include <vector>

#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/Rules/AbortNav/AbortNavRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace {

enum Arg { A1 = 1, A2 };

AbortNav* Self(lua_State* L) {
	AbortNav* r = CLuaHandle::GetHandleSynced(L) ? AbortNav::Find() : nullptr;
	if (r == nullptr) luaL_error(L, "KT1.AbortNav is off or not asked by synced code");
	return r;
}
int Int(lua_State* L, int i) { return luaL_checkint(L, i); }

int LAbortNav(lua_State* L) {
	std::vector<int32_t> units;
	if (lua_istable(L, A1)) {
		const int n = static_cast<int>(lua_objlen(L, A1));
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, A1, i);
			units.push_back(lua_toint(L, -1));
			lua_pop(L, 1);
		}
	}
	const int32_t player = lua_isnoneornil(L, A2) ? -1 : Int(L, A2);   // no player: a trusted synced caller, no ownership check
	lua_pushnumber(L, static_cast<float>(Self(L)->Abort(units, player)));
	return 1;
}
int LFrame(lua_State* L) {
	AbortNav* r = Self(L);
	const ScopedTimer t(hashString("KT1::AbortNav"));
	r->Frame(Int(L, A1));
	return 0;
}

} // namespace

void AbortNav::PushLua(lua_State* L) {
	static constexpr luaL_Reg DOORS[] = {{"AbortNav", LAbortNav}, {"Frame", LFrame}};
	for (const luaL_Reg& d : DOORS) LuaPushRawNamedCFunc(L, d.name, d.func);
}

} // namespace KT1
