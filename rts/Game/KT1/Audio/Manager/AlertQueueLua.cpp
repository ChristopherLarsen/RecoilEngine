// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "AlertQueueLua.h"

#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/streflop/streflop_cond.h"

#include <initializer_list>
#include <limits>
#include <string_view>
#include <type_traits>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Alert scheduling uses Recoil Lua precision");
constexpr int State = lua_upvalueindex(1);
constexpr lua_Number ElmosPerMapUnit = 8; // REQ OUT-0001, as in snd_alerts.lua.
constexpr lua_Number RetentionSeconds = 60; // REQ UI-GAP-001 R3, as in snd_alerts.lua.
constexpr int MaxLogEntries = 200; // DESIGN: existing snd_alerts.lua log bound.

// Store the original observable entry, position and list tables directly in Lua.
// The positive stack indices below stay valid across callbacks, including reentrant Request.
int Field(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	return lua_gettop(L);
}

lua_Number Number(lua_State* L, int index)
{
	// Recoil's luaL_checknumber rejects infinity, which Lua uses for the initial deadline.
	return lua_isnumber(L, index) ? lua_tonumber(L, index) : luaL_checknumber(L, index);
}

lua_Number NumberField(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	const auto value = Number(L, -1);
	lua_pop(L, 1);
	return value;
}

void SetNumber(lua_State* L, int table, const char* key, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, table, key);
}

void SetText(lua_State* L, int table, const char* key, const char* value)
{
	lua_pushstring(L, value);
	lua_setfield(L, table, key);
}

void SetCopy(lua_State* L, int table, const char* key, int value)
{
	lua_pushvalue(L, value);
	lua_setfield(L, table, key);
}

int Lookup(lua_State* L, int table, int key)
{
	lua_pushvalue(L, key);
	lua_gettable(L, table);
	return lua_gettop(L);
}

int ArraySize(lua_State* L, int table)
{
	return static_cast<int>(lua_objlen(L, table));
}

void ReadEntry(lua_State* L, int array, int index)
{
	lua_pushinteger(L, index);
	lua_gettable(L, array);
}

void WriteEntry(lua_State* L, int array, int index)
{
	lua_pushinteger(L, index);
	lua_insert(L, -2);
	lua_settable(L, array);
}

void Append(lua_State* L, int array, int entry)
{
	lua_pushvalue(L, entry);
	WriteEntry(L, array, ArraySize(L, array) + 1);
}

bool IsQueued(lua_State* L, int entry)
{
	lua_getfield(L, entry, "status");
	std::size_t length = 0;
	const char* status = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &length) : nullptr;
	const bool queued = status != nullptr && std::string_view(status, length) == "queued";
	lua_pop(L, 1);
	return queued;
}

lua_Number Now(lua_State* L, int hooks)
{
	lua_getfield(L, hooks, "now");
	lua_call(L, 0, 1);
	const auto now = Number(L, -1);
	lua_pop(L, 1);
	return now;
}

bool Near(lua_State* L, int entry, int position)
{
	const int old = Field(L, entry, "pos");
	const bool a = lua_isnil(L, old);
	const bool b = lua_isnil(L, position);
	bool near = a && b;
	if (!a && !b) {
		const auto oldX = NumberField(L, old, "x");
		const auto dx = oldX - NumberField(L, position, "x");
		const auto oldZ = NumberField(L, old, "z");
		const auto dz = oldZ - NumberField(L, position, "z");
		const auto radius = NumberField(L, State, "radius");
		near = math::pow(dx, 2.0f) + math::pow(dz, 2.0f) <= math::pow(radius, 2.0f);
	}
	lua_pop(L, 1);
	return near;
}

void Log(lua_State* L, int config, int entry, const char* status, int time = 0)
{
	const int log = Field(L, State, "log");
	lua_createtable(L, 0, 7);
	const int row = lua_gettop(L);
	for (const char* key : {"id", "kind"}) {
		lua_getfield(L, entry, key);
		lua_setfield(L, row, key);
	}
	SetText(L, row, "status", status);
	if (time != 0)
		SetCopy(L, row, "t", time);
	else {
		lua_getfield(L, entry, "t");
		lua_setfield(L, row, "t");
	}
	const int severities = Field(L, config, "severities");
	lua_getfield(L, entry, "rank");
	lua_gettable(L, severities);
	lua_setfield(L, row, "severity");
	lua_pop(L, 1);
	for (const char* key : {"pos", "count"}) {
		lua_getfield(L, entry, key);
		lua_setfield(L, row, key);
	}
	Append(L, log, row);
	const int size = ArraySize(L, log);
	if (size > MaxLogEntries) {
		for (int i = 1; i < size; ++i) {
			lua_rawgeti(L, log, i + 1);
			lua_rawseti(L, log, i);
		}
		lua_pushnil(L);
		lua_rawseti(L, log, size);
	}
	lua_pop(L, 2);
}

void Note(lua_State* L, int config, int entry, const char* status)
{
	SetText(L, entry, "status", status);
	Log(L, config, entry, status);
}

int NewEntry(lua_State* L, int kind, lua_Number now)
{
	lua_createtable(L, 0, 9);
	const int entry = lua_gettop(L);
	const auto id = NumberField(L, State, "nextId");
	SetNumber(L, State, "nextId", id + 1);
	SetNumber(L, entry, "id", id);
	SetCopy(L, entry, "kind", kind);
	SetNumber(L, entry, "t", now);
	SetNumber(L, entry, "count", 1);
	return entry;
}

int ReturnEntry(lua_State* L, int entry, const char* status)
{
	lua_pushvalue(L, entry);
	lua_pushstring(L, status);
	return 2;
}

int SanitizePosition(lua_State* L, int hooks)
{
	const int position = Field(L, 1, "pos");
	if (lua_toboolean(L, position)) {
		lua_getfield(L, hooks, "sanitize");
		if (lua_toboolean(L, -1)) {
			lua_pushvalue(L, position);
			lua_call(L, 1, 1);
			if (lua_toboolean(L, -1)) {
				lua_replace(L, position);
				return position;
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, hooks, "sanitize");
	const bool hasSanitizer = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!hasSanitizer) {
		lua_getfield(L, 1, "pos");
		if (lua_toboolean(L, -1)) {
			lua_replace(L, position);
			return position;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	lua_replace(L, position);
	return position;
}

bool Transmitting(lua_State* L, int hooks)
{
	lua_getfield(L, hooks, "transmission");
	if (lua_toboolean(L, -1))
		lua_call(L, 0, 1);
	const bool transmitting = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return transmitting;
}

int Request(lua_State* L)
{
	lua_settop(L, 1);
	const int config = Field(L, State, "config");
	const int hooks = Field(L, State, "hooks");
	const auto now = Now(L, hooks);
	const int kinds = Field(L, config, "kinds");
	const int initialKind = Field(L, 1, "kind");
	const int definition = Lookup(L, kinds, initialKind);
	if (!lua_toboolean(L, definition)) {
		const int entry = NewEntry(L, Field(L, 1, "kind"), now);
		SetNumber(L, entry, "rank", 1);
		Note(L, config, entry, "dropped_unknown");
		return ReturnEntry(L, entry, "dropped_unknown");
	}

	const int ranks = Field(L, State, "rank");
	const int requested = Field(L, 1, "severity");
	const int fallback = Field(L, definition, "severity");
	const int rank = Lookup(L, ranks, lua_toboolean(L, requested) ? requested : fallback);
	if (!lua_toboolean(L, rank)) {
		Lookup(L, ranks, fallback);
		lua_replace(L, rank);
	}
	const int position = SanitizePosition(L, hooks);
	const bool transmission = Transmitting(L, hooks);
	const int kind = Field(L, 1, "kind");
	const int entries = Field(L, State, "entries");
	if (!transmission) {
		for (int index = ArraySize(L, entries); index > 0; --index) {
			ReadEntry(L, entries, index);
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "kind");
			const bool sameKind = lua_equal(L, -1, kind);
			lua_pop(L, 1);
			if (!sameKind) {
				lua_pop(L, 1);
				continue;
			}
			const auto elapsed = now - NumberField(L, entry, "last");
			if (elapsed <= NumberField(L, config, "merge_window_s") && Near(L, entry, position)) {
				const auto count = NumberField(L, entry, "count") + 1;
				SetNumber(L, entry, "count", count);
				SetNumber(L, entry, "last", now);
				if (lua_toboolean(L, position))
					SetCopy(L, entry, "pos", position);
				lua_getfield(L, entry, "rank");
				const bool raises = lua_lessthan(L, -1, rank);
				lua_pop(L, 1);
				if (raises)
					SetCopy(L, entry, "rank", rank);
				lua_pushnumber(L, now);
				Log(L, config, entry, "merged", lua_gettop(L));
				return ReturnEntry(L, entry, "merged");
			}
			lua_pop(L, 1);
		}
	}

	const int entry = NewEntry(L, kind, now);
	lua_getfield(L, definition, "event");
	lua_setfield(L, entry, "event");
	SetCopy(L, entry, "rank", rank);
	SetCopy(L, entry, "pos", position);
	if (transmission) {
		Note(L, config, entry, "dropped_transmission");
		return ReturnEntry(L, entry, "dropped_transmission");
	}
	SetNumber(L, entry, "last", now);
	SetText(L, entry, "status", "queued");
	Append(L, entries, entry);
	return ReturnEntry(L, entry, "queued");
}

void Prune(lua_State* L, int entries, lua_Number now)
{
	const int size = ArraySize(L, entries);
	int next = 1;
	for (int index = 1; index <= size; ++index) {
		ReadEntry(L, entries, index);
		const int entry = lua_gettop(L);
		if (now - NumberField(L, entry, "last") <= RetentionSeconds || IsQueued(L, entry))
			WriteEntry(L, entries, next++);
		else
			lua_pop(L, 1);
	}
	for (int index = ArraySize(L, entries); index >= next; --index) {
		lua_pushnil(L);
		WriteEntry(L, entries, index);
	}
}

bool ComesFirst(lua_State* L, int entry, int incumbent)
{
	if (lua_isnil(L, incumbent))
		return true;
	const int rank = Field(L, entry, "rank");
	const int incumbentRank = Field(L, incumbent, "rank");
	bool first = lua_lessthan(L, incumbentRank, rank);
	if (!first && lua_equal(L, rank, incumbentRank)) {
		const int id = Field(L, entry, "id");
		const int incumbentId = Field(L, incumbent, "id");
		first = lua_lessthan(L, id, incumbentId);
		lua_pop(L, 2);
	}
	lua_pop(L, 2);
	return first;
}

int Step(lua_State* L)
{
	const int config = Field(L, State, "config");
	const int hooks = Field(L, State, "hooks");
	const auto now = Now(L, hooks);
	const int entries = Field(L, State, "entries");
	Prune(L, entries, now);
	if (now < NumberField(L, State, "busyUntil"))
		return 0;
	lua_pushnil(L);
	const int best = lua_gettop(L);
	for (;;) {
		lua_pushnil(L);
		lua_replace(L, best);
		for (int index = 1; ; ++index) {
			lua_rawgeti(L, entries, index);
			const int entry = lua_gettop(L);
			if (lua_isnil(L, entry)) {
				lua_pop(L, 1);
				break;
			}
			if (IsQueued(L, entry)) {
				const auto age = now - NumberField(L, entry, "t");
				if (age > NumberField(L, config, "stale_s")) {
					Note(L, config, entry, "dropped_stale");
				} else if (ComesFirst(L, entry, best)) {
					lua_replace(L, best);
					continue;
				}
			}
			lua_pop(L, 1);
		}
		if (lua_isnil(L, best))
			return 0;
		lua_getfield(L, hooks, "play");
		lua_pushvalue(L, best);
		lua_call(L, 1, 1);
		Note(L, config, best, "played");
		if (lua_toboolean(L, -1)) {
			lua_pushnumber(L, 0);
			const bool positive = lua_lessthan(L, -1, -2);
			lua_pop(L, 1);
			if (positive) {
				const auto duration = lua_tonumber(L, -1);
				SetNumber(L, State, "busyUntil", now + duration + NumberField(L, config, "gap_s"));
				return 0;
			}
		}
		lua_pop(L, 1);
	}
}

int Entries(lua_State* L) { Field(L, State, "entries"); return 1; }
int ActivityLog(lua_State* L) { Field(L, State, "log"); return 1; }
int BusyUntil(lua_State* L) { Field(L, State, "busyUntil"); return 1; }

} // namespace

int NewAlertQueue(lua_State* L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return 0;
	const int severities = Field(L, 1, "severities");
	const int radius = Field(L, 1, "merge_radius_mu");
	if (!lua_istable(L, severities) || !lua_isnumber(L, radius))
		return 0;
	lua_createtable(L, 0, 8);
	const int state = lua_gettop(L);
	SetCopy(L, state, "config", 1);
	SetCopy(L, state, "hooks", 2);
	SetNumber(L, state, "nextId", 1);
	SetNumber(L, state, "busyUntil", -std::numeric_limits<lua_Number>::infinity());
	SetNumber(L, state, "radius", lua_tonumber(L, radius) * ElmosPerMapUnit);
	for (const char* key : {"entries", "log"}) {
		lua_newtable(L);
		lua_setfield(L, state, key);
	}
	lua_newtable(L);
	const int ranks = lua_gettop(L);
	for (int index = 1; ; ++index) {
		lua_rawgeti(L, severities, index);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			break;
		}
		lua_pushnumber(L, static_cast<lua_Number>(index));
		lua_settable(L, ranks);
	}
	lua_setfield(L, state, "rank");
	lua_createtable(L, 0, 5);
	const int queue = lua_gettop(L);
	static constexpr luaL_Reg methods[] = {{"Request", Request}, {"Step", Step}, {"Entries", Entries},
		{"Log", ActivityLog}, {"BusyUntil", BusyUntil}, {nullptr, nullptr}};
	for (const auto* method = methods; method->name != nullptr; ++method) {
		lua_pushvalue(L, state);
		lua_pushcclosure(L, method->func, 1);
		lua_setfield(L, queue, method->name);
	}
	LOG("[KT1] alert queue native");
	return 1;
}

} // namespace KT1::Audio
