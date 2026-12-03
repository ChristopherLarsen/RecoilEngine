// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundViewLua.h"

#include "lib/lua/include/LuaInclude.h"

#include <type_traits>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Sound camera height must match Recoil Lua precision");

// The camera, alliance and terrain callbacks can replace Spring. Resolve each method at its point of use.
void PushMethod(lua_State* L, const char* method)
{
	lua_pushvalue(L, 2);
	lua_call(L, 0, 1);
	lua_getfield(L, -1, method);
	lua_remove(L, -2);
}

void Viewer(lua_State* L, int results)
{
	lua_pushvalue(L, 1);
	lua_call(L, 0, results);
}

lua_Number Number(lua_State* L, int index)
{
	return lua_isnumber(L, index) ? lua_tonumber(L, index) : luaL_checknumber(L, index);
}

} // namespace

int SoundVisible(lua_State* L)
{
	lua_settop(L, 6);
	const int team = 6;
	Viewer(L, 3);
	if (lua_toboolean(L, -1)) {
		lua_pushboolean(L, true);
		return 1;
	}
	const bool checkAlliance = lua_toboolean(L, team) && !lua_equal(L, team, -3);
	lua_pop(L, 3);
	if (checkAlliance) {
		PushMethod(L, "AreTeamsAllied");
		lua_pushvalue(L, team);
		Viewer(L, 1);
		lua_call(L, 2, 1);
		if (lua_toboolean(L, -1)) {
			lua_pushboolean(L, true);
			return 1;
		}
		lua_pop(L, 1);
	}
	Viewer(L, 1);
	const bool own = lua_equal(L, team, -1);
	lua_pop(L, 1);
	if (own) {
		lua_pushboolean(L, true);
		return 1;
	}
	PushMethod(L, "IsPosInLos");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	Viewer(L, 2);
	lua_remove(L, -2);
	lua_call(L, 4, 1);
	lua_pushboolean(L, lua_toboolean(L, -1));
	return 1;
}

int SoundCameraHeight(lua_State* L)
{
	lua_settop(L, 2);
	if (lua_toboolean(L, 1)) {
		lua_pushvalue(L, 1);
		return 1;
	}
	PushMethod(L, "GetCameraPosition");
	lua_call(L, 0, 3);
	if (!lua_toboolean(L, 3) || !lua_toboolean(L, 4)) {
		lua_pushnumber(L, 0);
		return 1;
	}
	PushMethod(L, "GetGroundHeight");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 5);
	lua_call(L, 2, 1);
	const auto ground = lua_toboolean(L, -1) ? Number(L, -1) : 0;
	lua_pushnumber(L, Number(L, 4) - ground);
	return 1;
}

int SoundTeamFaction(lua_State* L)
{
	lua_settop(L, 3);
	PushMethod(L, "GetTeamInfo");
	lua_pushvalue(L, 3);
	lua_pushboolean(L, false);
	lua_call(L, 2, 5);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_gettable(L, 1);
	return 1;
}

} // namespace KT1::Audio
