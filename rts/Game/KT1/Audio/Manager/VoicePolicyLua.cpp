// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "VoicePolicyLua.h"

#include "Game/KT1/Data/Number.h"
#include "SoundManifest.h"
#include "VoicePolicy.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <new>
#include <type_traits>
#include <utility>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Voice timing must use the same precision as Recoil Lua");

struct VoiceGaps {
	float shot = 1.05f; // DESIGN: near the shipped snd_throttle.lua default.
	float cap = 60.5f; // DESIGN: near the shipped snd_throttle.lua default.
};

constexpr char StateType[] = "KT1.VoiceThrottle";

struct ThrottleHandle {
	VoiceThrottle* throttle;
};

bool Gap(const Data::Node& root, const char* key, float& seconds)
{
	const auto* value = root.Find(key);
	if (value == nullptr || value->kind == Data::Node::Kind::Null
			|| (value->kind == Data::Node::Kind::Bool && !value->boolean))
		return true;
	return value->kind == Data::Node::Kind::Number && Data::ReadNumber(value->text, seconds) == Data::NumberError::Ok;
}

int DeleteVoiceThrottle(lua_State* L)
{
	auto* handle = static_cast<ThrottleHandle*>(luaL_checkudata(L, 1, StateType));
	delete std::exchange(handle->throttle, nullptr);
	return 0;
}

VoiceThrottle* Throttle(lua_State* L)
{
	auto* handle = static_cast<ThrottleHandle*>(lua_touserdata(L, lua_upvalueindex(1)));
	return handle != nullptr ? handle->throttle : nullptr;
}

int Shot(lua_State* L)
{
	auto* throttle = Throttle(L);
	if (throttle == nullptr)
		return luaL_error(L, "voice throttle handle is closed");
	const int army = luaL_checkint(L, 1);
	const bool ready = lua_toboolean(L, 2);
	const auto now = luaL_checknumber(L, 3);
	lua_pushboolean(L, throttle->Shot(army, 0, ready, now));   // the old Lua call names no unit: one stands for the army
	return 1;
}

int Cap(lua_State* L)
{
	auto* throttle = Throttle(L);
	if (throttle == nullptr)
		return luaL_error(L, "voice throttle handle is closed");
	const int army = luaL_checkint(L, 1);
	const auto count = luaL_checknumber(L, 2);
	std::optional<float> cap;
	if (!lua_isnoneornil(L, 3) && !(lua_isboolean(L, 3) && !lua_toboolean(L, 3)))
		cap = luaL_checknumber(L, 3);
	const auto now = luaL_checknumber(L, 4);
	lua_pushboolean(L, throttle->Cap(army, count, cap, now));
	return 1;
}

} // namespace

int NewVoiceThrottle(lua_State* L, bool design)
{
	VoiceGaps gaps;
	bool present = false;
	const auto roster = ReadArchivedSoundTable(design, "snd_roster", &present);
	if ((!roster && present) || (roster && (!Gap(roster->root, "shot_gap_s", gaps.shot) || !Gap(roster->root, "cap_gap_s", gaps.cap))))
		return 0;

	if (luaL_newmetatable(L, StateType)) {
		lua_pushcfunction(L, DeleteVoiceThrottle);
		lua_setfield(L, -2, "__gc");
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "__metatable");
	}
	lua_pop(L, 1);

	auto* handle = new (lua_newuserdata(L, sizeof(ThrottleHandle))) ThrottleHandle{nullptr};
	luaL_getmetatable(L, StateType);
	lua_setmetatable(L, -2);
	handle->throttle = new VoiceThrottle(gaps.shot, gaps.cap);
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, Shot, 1);
	lua_pushvalue(L, -2);
	lua_pushcclosure(L, Cap, 1);
	LOG("[KT1] voice throttle native: %s", roster ? roster->path.c_str() : "shipped defaults");
	return 2;
}

int ReadEffectiveVolume(lua_State* L)
{
	if (lua_toboolean(L, 3) && lua_type(L, 1) == LUA_TSTRING) {
		std::size_t size;
		const char* name = lua_tolstring(L, 1, &size);
		if (MutedWhenPaused(std::string_view(name, size))) {
			lua_pushnumber(L, 0);
			return 1;
		}
	}
	lua_pushvalue(L, 2);
	return 1;
}

} // namespace KT1::Audio
