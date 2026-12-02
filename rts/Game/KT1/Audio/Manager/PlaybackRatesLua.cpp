// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "PlaybackRatesLua.h"

#include "PlaybackAdmission.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <new>
#include <type_traits>
#include <utility>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Audio admission must use the same precision as Recoil Lua");
constexpr char StateType[] = "KT1.PlaybackRates";

struct StateHandle {
	PlaybackAdmission* state;
};

int DeleteState(lua_State* L)
{
	auto* handle = static_cast<StateHandle*>(luaL_checkudata(L, 1, StateType));
	delete std::exchange(handle->state, nullptr);
	return 0;
}

PlaybackAdmission* State(lua_State* L)
{
	auto* handle = static_cast<StateHandle*>(lua_touserdata(L, lua_upvalueindex(1)));
	return handle != nullptr ? handle->state : nullptr;
}

std::string_view Text(lua_State* L, int arg)
{
	std::size_t length;
	const char* value = luaL_checklstring(L, arg, &length);
	return std::string_view(value, length);
}

std::optional<std::string_view> OptionalText(lua_State* L, int arg)
{
	if (lua_isnoneornil(L, arg))
		return std::nullopt;
	return Text(L, arg);
}

std::optional<float> OptionalRate(lua_State* L, int arg)
{
	if (lua_isnoneornil(L, arg) || (lua_isboolean(L, arg) && !lua_toboolean(L, arg)))
		return std::nullopt;
	return luaL_checknumber(L, arg);
}

int CheckRate(lua_State* L)
{
	const auto* state = State(L);
	if (state == nullptr)
		return luaL_error(L, "playback rates handle is closed");
	const auto event = Text(L, 1);
	const auto unitEvent = OptionalText(L, 2);
	const PlaybackRate rate{OptionalRate(L, 3), OptionalRate(L, 4)};
	const auto now = luaL_checknumber(L, 5);
	const auto result = state->CheckRate(event, unitEvent, rate, now);
	if (result == RateCheck::Allowed)
		return 0;
	lua_pushstring(L, result == RateCheck::Event ? "rate" : "rate_unit");
	return 1;
}

int SpendTier(lua_State* L)
{
	auto* state = State(L);
	if (state == nullptr)
		return luaL_error(L, "playback rates handle is closed");
	const auto tier = Text(L, 1);
	const auto budget = luaL_checknumber(L, 2);
	const auto density = luaL_checknumber(L, 3);
	const auto now = luaL_checknumber(L, 4);
	lua_pushboolean(L, state->SpendTier(tier, budget, density, now));
	return 1;
}

int RecordRates(lua_State* L)
{
	auto* state = State(L);
	if (state == nullptr)
		return luaL_error(L, "playback rates handle is closed");
	const auto event = Text(L, 1);
	const auto unitEvent = OptionalText(L, 2);
	const auto now = luaL_checknumber(L, 3);
	state->RecordRates(event, unitEvent, now);
	return 0;
}

constexpr int ActiveRows = lua_upvalueindex(1);

void PruneRows(lua_State* L, int now)
{
	const auto size = static_cast<int>(lua_objlen(L, ActiveRows));
	int next = 1;
	for (int index = 1; index <= size; ++index) {
		lua_rawgeti(L, ActiveRows, index);
		lua_getfield(L, -1, "expire");
		const bool alive = lua_lessthan(L, now, -1);
		lua_pop(L, 1);
		if (alive)
			lua_rawseti(L, ActiveRows, next++);
		else
			lua_pop(L, 1);
	}
	for (int index = size; index >= next; --index) {
		lua_pushnil(L);
		lua_rawseti(L, ActiveRows, index);
	}
}

struct VoiceMatch {
	int count = 0;
	int lowestIndex = 0;
};

// Leaves the priority on the stack. The strict comparison keeps the first equal-priority voice.
VoiceMatch MatchVoices(lua_State* L, int channel)
{
	VoiceMatch result;
	lua_pushnil(L);
	const int priorityIndex = lua_gettop(L);
	for (int index = 1; ; ++index) {
		lua_rawgeti(L, ActiveRows, index);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		lua_getfield(L, -1, "ch");
		const bool matches = lua_equal(L, -1, channel);
		lua_pop(L, 1);
		if (matches) {
			++result.count;
			lua_getfield(L, -1, "prio");
			if (!lua_toboolean(L, priorityIndex) || lua_lessthan(L, -1, priorityIndex)) {
				lua_replace(L, priorityIndex);
				result.lowestIndex = index;
			} else {
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	return result;
}

int AdmitVoice(lua_State* L)
{
	const auto limit = luaL_checknumber(L, 2);
	luaL_checkany(L, 3);
	luaL_checkany(L, 4);
	PruneRows(L, 4);
	const auto match = MatchVoices(L, 1);
	if (static_cast<lua_Number>(match.count) >= limit) {
		if (!lua_toboolean(L, -1) || !lua_lessthan(L, -1, 3)) {
			lua_pushboolean(L, false);
			return 1;
		}
		const auto size = static_cast<int>(lua_objlen(L, ActiveRows));
		for (int index = match.lowestIndex; index < size; ++index) {
			lua_rawgeti(L, ActiveRows, index + 1);
			lua_rawseti(L, ActiveRows, index);
		}
		lua_pushnil(L);
		lua_rawseti(L, ActiveRows, size);
	}
	lua_pushboolean(L, true);
	return 1;
}

int TrackVoice(lua_State* L)
{
	lua_settop(L, 4);
	lua_createtable(L, 0, 4);
	const char* fields[] = {"ch", "prio", "expire", "name"};
	for (int index = 0; index < 4; ++index) {
		lua_pushvalue(L, index + 1);
		lua_setfield(L, -2, fields[index]);
	}
	lua_rawseti(L, ActiveRows, static_cast<int>(lua_objlen(L, ActiveRows)) + 1);
	return 0;
}

int PruneVoices(lua_State* L)
{
	luaL_checkany(L, 1);
	PruneRows(L, 1);
	return 0;
}

int CountVoices(lua_State* L)
{
	const auto match = MatchVoices(L, 1);
	lua_pushnumber(L, static_cast<lua_Number>(match.count));
	return 1;
}

} // namespace

int NewPlaybackRates(lua_State* L)
{
	if (luaL_newmetatable(L, StateType)) {
		lua_pushcfunction(L, DeleteState);
		lua_setfield(L, -2, "__gc");
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "__metatable");
	}
	lua_pop(L, 1);
	auto* handle = new (lua_newuserdata(L, sizeof(StateHandle))) StateHandle{nullptr};
	luaL_getmetatable(L, StateType);
	lua_setmetatable(L, -2);
	handle->state = new PlaybackAdmission;
	const int owner = lua_gettop(L);
	for (const auto callback : {CheckRate, SpendTier, RecordRates}) {
		lua_pushvalue(L, owner);
		lua_pushcclosure(L, callback, 1);
	}
	LOG("[KT1] playback rates native");
	return 3;
}

int NewVoiceLedger(lua_State* L)
{
	// Keep the original live list and row objects observable through WG.sound.Active().
	luaL_checktype(L, 1, LUA_TTABLE);
	for (const auto callback : {AdmitVoice, TrackVoice, PruneVoices, CountVoices}) {
		lua_pushvalue(L, 1);
		lua_pushcclosure(L, callback, 1);
	}
	LOG("[KT1] voice ledger native");
	return 4;
}

} // namespace KT1::Audio
