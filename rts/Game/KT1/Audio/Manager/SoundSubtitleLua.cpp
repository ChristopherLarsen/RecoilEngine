// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundSubtitleLua.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1::Audio {
namespace {

void PushCaptionField(lua_State* L, int cue, const char* suffix)
{
	lua_pushliteral(L, "voice.");
	lua_pushvalue(L, cue);
	lua_pushstring(L, suffix);
	lua_concat(L, 3);
	lua_gettable(L, 1);
}

void PushStringSub(lua_State* L, int value, int first, int last = 0)
{
	lua_getfield(L, value, "sub");
	lua_pushvalue(L, value);
	lua_pushinteger(L, first);
	if (last != 0)
		lua_pushinteger(L, last);
	lua_call(L, last == 0 ? 2 : 3, 1);
}

void ReplaceTop(lua_State* L, const char* pattern, const char* replacement)
{
	const int value = lua_gettop(L);
	lua_getfield(L, value, "gsub");
	lua_pushvalue(L, value);
	lua_pushstring(L, pattern);
	lua_pushstring(L, replacement);
	lua_call(L, 3, 1);
	lua_replace(L, value);
}

void PushDefaultCaption(lua_State* L, int event)
{
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, event);
	lua_call(L, 1, 1);
	const int words = lua_gettop(L);
	ReplaceTop(L, "^alert_", "Alert: ");
	ReplaceTop(L, "^ack_", "");
	ReplaceTop(L, "^voice_", "");
	ReplaceTop(L, "[_%.]", " ");

	PushStringSub(L, words, 1, 1);
	lua_getfield(L, -1, "upper");
	lua_insert(L, -2);
	lua_call(L, 1, 1);
	PushStringSub(L, words, 2);
	lua_pushliteral(L, ".");
	lua_concat(L, 3);
	lua_remove(L, words);
}

void SetFieldFrom(lua_State* L, int row, const char* key, int value)
{
	lua_pushvalue(L, value);
	lua_setfield(L, row, key);
}

} // namespace

int BuildSoundSubtitle(lua_State* L)
{
	lua_settop(L, 7);
	constexpr int cue = 3;
	constexpr int text = 4;
	constexpr int event = 5;
	constexpr int channel = 6;
	constexpr int length = 7;

	if (!lua_toboolean(L, text)) {
		PushDefaultCaption(L, event);
		lua_replace(L, text);
		lua_getglobal(L, "tostring");
		lua_pushvalue(L, cue);
		lua_call(L, 1, 1);
		lua_pushboolean(L, true);
		lua_settable(L, 2);
	}

	lua_createtable(L, 0, 6);
	const int row = lua_gettop(L);
	SetFieldFrom(L, row, "id", cue);
	SetFieldFrom(L, row, "text", text);

	PushCaptionField(L, cue, ".speaker");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	lua_setfield(L, row, "speaker");

	lua_getglobal(L, "tonumber");
	PushCaptionField(L, cue, ".seconds");
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		if (lua_toboolean(L, length))
			lua_pushvalue(L, length);
		else
			lua_pushnumber(L, 2);
	}
	lua_setfield(L, row, "seconds");
	SetFieldFrom(L, row, "event", event);
	SetFieldFrom(L, row, "channel", channel);
	return 1;
}

} // namespace KT1::Audio
