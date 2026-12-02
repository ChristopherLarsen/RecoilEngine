// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "BuildLoopLua.h"

#include "Game/KT1/Core/FxEvents/FxBuildWork.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>

namespace KT1::Audio {
namespace {

namespace Fx = Core::Fx;
static_assert(std::is_same_v<lua_Number, float>, "Construction loop time matches Recoil Lua");

std::optional<int32_t> Integer(lua_State* L, int index)
{
	if (lua_type(L, index) != LUA_TNUMBER)
		return std::nullopt;
	const double value = lua_tonumber(L, index);
	if (!std::isfinite(value) || std::floor(value) != value || value < std::numeric_limits<int32_t>::min()
		|| value > std::numeric_limits<int32_t>::max())
		return std::nullopt;
	return static_cast<int32_t>(value);
}

bool ReadWorking(lua_State* L, std::vector<Fx::WorkingBuilder>& working)
{
	const auto length = static_cast<int>(lua_objlen(L, 2));
	working.reserve(length);
	for (int i = 1; i <= length; ++i) {
		lua_rawgeti(L, 2, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_getfield(L, -1, "u");
		const auto unit = Integer(L, -1);
		lua_getfield(L, -2, "d");
		const bool isNumber = lua_type(L, -1) == LUA_TNUMBER;
		const float distance = lua_tonumber(L, -1);
		lua_pop(L, 3);
		if (!unit || !isNumber || !std::isfinite(distance))
			return false;
		working.push_back({*unit, distance});
	}
	return true;
}

} // namespace

int BuildLoopsDue(lua_State* L)
{
	const auto limit = Integer(L, 4);
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TNUMBER || !limit)
		return 0;
	const float now = lua_tonumber(L, 3);
	std::vector<Fx::WorkingBuilder> working;
	if (!ReadWorking(L, working))
		return 0;

	std::vector<Fx::LoopState> before;
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		const auto unit = Integer(L, -2);
		const bool isNumber = lua_type(L, -1) == LUA_TNUMBER;
		const float next = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!unit || !isNumber) {
			lua_pop(L, 1);
			return 0;
		}
		before.push_back({*unit, next});
	}
	auto state = before;
	std::vector<int32_t> due;
	Fx::BuildWorkConfig config;
	config.hear_max = *limit;
	Fx::LoopsDue(config, state, working, now, due);
	for (const auto& old : before) {
		if (std::none_of(state.begin(), state.end(), [&](const auto& entry) { return entry.unit == old.unit; })) {
			lua_pushnil(L);
			lua_rawseti(L, 1, old.unit);
		}
	}
	for (const auto& entry : state) {
		lua_pushnumber(L, entry.due);
		lua_rawseti(L, 1, entry.unit);
	}
	lua_createtable(L, static_cast<int>(due.size()), 0);
	int index = 1;
	for (const int32_t unit : due) {
		lua_pushnumber(L, static_cast<lua_Number>(unit));
		lua_rawseti(L, -2, index++);
	}
	return 1;
}

int BuildLoopNext(lua_State* L)
{
	const auto unit = Integer(L, 2);
	const bool hasLength = lua_toboolean(L, 4);
	if (!lua_istable(L, 1) || !unit || lua_type(L, 3) != LUA_TNUMBER
		|| (hasLength && lua_type(L, 4) != LUA_TNUMBER))
		return 0;
	const float now = lua_tonumber(L, 3);
	const float length = hasLength ? lua_tonumber(L, 4) : 1.0f;
	std::vector<Fx::LoopState> next;
	Fx::LoopNext({}, next, *unit, now, length);
	lua_pushnumber(L, next.front().due);
	lua_rawseti(L, 1, *unit);
	lua_pushboolean(L, true);
	return 1;
}

int StepMoveLoops(lua_State* L)
{
	lua_settop(L, 4);
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TNUMBER);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	const auto now = lua_tonumber(L, 2);
	constexpr float Minimum = 0.5f; // DESIGN: shortest move sound pass in the Lua manager.
	constexpr float Overlap = 0.95f; // DESIGN: start before the prior pass ends, as in the Lua manager.
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		luaL_checktype(L, -1, LUA_TNUMBER);
		const auto deadline = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!(now >= deadline))
			continue;

		const int unit = lua_gettop(L);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, unit);
		lua_call(L, 1, 1);
		const bool valid = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_pushvalue(L, unit);
		if (valid) {
			lua_pushvalue(L, 4);
			lua_pushvalue(L, unit);
			lua_call(L, 1, 1);
			const auto length = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : luaL_checknumber(L, -1);
			lua_pop(L, 1);
			lua_pushnumber(L, Fx::NextLoopDeadline(now, length, Minimum, Overlap));
		} else {
			lua_pushnil(L);
		}
		lua_settable(L, 1);
	}
	return 0;
}

} // namespace KT1::Audio
