// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundDeviceLua.h"

#include "lib/lua/include/LuaInclude.h"

#include <type_traits>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Audio recovery timers must match Recoil Lua precision");
constexpr lua_Number FailureRun = 4; // REQ Q52: consecutive distinct-sound failures for device loss.
constexpr int DistinctSounds = 2; // REQ Q52: multiple sounds distinguish a device failure from a bad asset.
constexpr lua_Number ProbeSeconds = 5; // REQ Q52: interval for probing a lost device.

bool Flag(lua_State* L, const char* name)
{
	lua_getfield(L, 1, name);
	const bool value = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

lua_Number Number(lua_State* L, int index)
{
	return lua_isnumber(L, index) ? lua_tonumber(L, index) : luaL_checknumber(L, index);
}

lua_Number ReadNumber(lua_State* L, const char* name)
{
	lua_getfield(L, 1, name);
	const auto value = Number(L, -1);
	lua_pop(L, 1);
	return value;
}

void WriteNumber(lua_State* L, const char* name, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, 1, name);
}

void WriteFlag(lua_State* L, const char* name, bool value)
{
	lua_pushboolean(L, value);
	lua_setfield(L, 1, name);
}

lua_Number Now(lua_State* L)
{
	lua_pushvalue(L, 2);
	lua_call(L, 0, 1);
	const auto value = Number(L, -1);
	lua_pop(L, 1);
	return value;
}

void PushSpring(lua_State* L, const char* method)
{
	lua_pushvalue(L, 3);
	lua_call(L, 0, 1);
	lua_getfield(L, -1, method);
	lua_remove(L, -2);
}

void Echo(lua_State* L, const char* message)
{
	PushSpring(L, "Echo");
	lua_pushstring(L, message);
	lua_call(L, 1, 0);
}

void Recovery(lua_State* L)
{
	lua_newtable(L);
	lua_setfield(L, 1, "names");
	WriteNumber(L, "fails", 0);
	if (Flag(L, "lost")) {
		WriteFlag(L, "lost", false);
		WriteNumber(L, "recovered", ReadNumber(L, "recovered") + 1);
		lua_getfield(L, 1, "onRecover");
		if (lua_toboolean(L, -1))
			lua_call(L, 0, 0);
		else
			lua_pop(L, 1);
		Echo(L, "[SND] audio device back");
	}
}

int CountFailingSounds(lua_State* L)
{
	lua_getfield(L, 1, "names");
	const int names = lua_gettop(L);
	luaL_checktype(L, names, LUA_TTABLE);
	if (lua_toboolean(L, 4))
		lua_pushvalue(L, 4);
	else
		lua_pushliteral(L, "?");
	lua_pushboolean(L, true);
	lua_settable(L, names);
	int distinct = 0;
	lua_pushnil(L);
	while (lua_next(L, names)) {
		++distinct;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return distinct;
}

void Failure(lua_State* L)
{
	WriteNumber(L, "fails", ReadNumber(L, "fails") + 1);
	const int distinct = CountFailingSounds(L);
	if (!Flag(L, "lost") && ReadNumber(L, "fails") >= FailureRun && distinct >= DistinctSounds) {
		WriteNumber(L, "lostCount", ReadNumber(L, "lostCount") + 1);
		WriteFlag(L, "lost", true);
		Echo(L, "[SND] audio device lost: sounds are dropped until the engine takes one again");
	}
	if (Flag(L, "lost"))
		WriteNumber(L, "nextProbe", Now(L) + ProbeSeconds);
}

} // namespace

int SoundDeviceBlocked(lua_State* L)
{
	lua_settop(L, 2);
	lua_getfield(L, 1, "lost");
	if (!lua_toboolean(L, -1))
		return 1;
	lua_pop(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 0, 1);
	lua_getfield(L, 1, "nextProbe");
	const bool blocked = lua_lessthan(L, -2, -1);
	lua_pushboolean(L, blocked);
	return 1;
}

int PlaySoundDevice(lua_State* L)
{
	const int end = lua_gettop(L);
	luaL_checkany(L, 4);
	bool accepted = false;
	if (!Flag(L, "fault")) {
		luaL_checkstack(L, end, "sound device arguments");
		PushSpring(L, "PlaySoundFile");
		for (int index = 4; index <= end; ++index)
			lua_pushvalue(L, index);
		const int result = lua_pcall(L, end - 3, 1, 0);
		accepted = result == 0 && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
		lua_pop(L, 1);
	}
	if (accepted)
		Recovery(L);
	else
		Failure(L);
	lua_pushboolean(L, accepted);
	return 1;
}

} // namespace KT1::Audio
