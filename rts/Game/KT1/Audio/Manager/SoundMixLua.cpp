// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundMixLua.h"

#include "lib/lua/include/LuaInclude.h"
#include "lib/streflop/streflop_cond.h"

#include <algorithm>
#include <string_view>
#include <type_traits>

namespace KT1::Audio {
namespace {

static_assert(std::is_same_v<lua_Number, float>, "Sound mixer timing uses Recoil Lua precision");

lua_Number Number(lua_State* L, int index)
{
	return lua_isnumber(L, index) ? lua_tonumber(L, index) : luaL_checknumber(L, index);
}

int Field(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	return lua_gettop(L);
}

lua_Number ReadNumber(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	const auto value = Number(L, -1);
	lua_pop(L, 1);
	return value;
}

bool ReadFlag(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	const bool value = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

bool IsText(lua_State* L, int index, std::string_view expected)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t size = 0;
	const char* text = lua_tolstring(L, index, &size);
	return std::string_view(text, size) == expected;
}

bool FieldIsText(lua_State* L, int table, const char* key, std::string_view expected)
{
	lua_getfield(L, table, key);
	const bool matches = IsText(L, -1, expected);
	lua_pop(L, 1);
	return matches;
}

void WriteNumber(lua_State* L, int table, const char* key, lua_Number value)
{
	lua_pushnumber(L, value);
	lua_setfield(L, table, key);
}

void WriteLayerValue(lua_State* L, int table, int id, lua_Number value)
{
	lua_pushvalue(L, id);
	lua_pushnumber(L, value);
	lua_settable(L, table);
}

void WriteValue(lua_State* L, int state, const char* table, int id, lua_Number value)
{
	const int target = Field(L, state, table);
	WriteLayerValue(L, target, id, value);
	lua_pop(L, 1);
}

bool IsDue(lua_State* L, int at)
{
	return lua_lessthan(L, at, 3) || lua_equal(L, at, 3);
}

lua_Number CallNumber(lua_State* L, int callback)
{
	lua_pushvalue(L, callback);
	lua_call(L, 0, 1);
	const auto value = Number(L, -1);
	lua_pop(L, 1);
	return value;
}

lua_Number ReadPoint(lua_State* L, int point, int index)
{
	lua_pushinteger(L, index);
	lua_gettable(L, point);
	const auto result = Number(L, -1);
	lua_pop(L, 1);
	return result;
}

lua_Number CurveGain(lua_State* L, int curve, lua_Number height)
{
	const int last = static_cast<int>(lua_objlen(L, curve));
	// Array positions are the height and gain of each ambience control point.
	lua_pushinteger(L, 1);
	lua_gettable(L, curve);
	const int point = lua_gettop(L);
	auto startHeight = ReadPoint(L, point, 1);
	auto startGain = ReadPoint(L, point, 2);
	lua_pop(L, 1);
	if (height <= startHeight)
		return startGain;
	for (int i = 2; i <= last; ++i) {
		lua_pushinteger(L, i);
		lua_gettable(L, curve);
		const int endPoint = lua_gettop(L);
		const auto endHeight = ReadPoint(L, endPoint, 1);
		const auto endGain = ReadPoint(L, endPoint, 2);
		lua_pop(L, 1);
		if (height <= endHeight)
			return startGain + (endGain - startGain) * (height - startHeight) / (endHeight - startHeight);
		startHeight = endHeight;
		startGain = endGain;
	}
	return startGain;
}

lua_Number Gain(lua_State* L, int layer, lua_Number height)
{
	if (FieldIsText(L, layer, "needs", "water") && !ReadFlag(L, 1, "waterNear"))
		return 0;
	const auto scale = ReadNumber(L, layer, "gain");
	const int curve = Field(L, layer, "height");
	auto gain = scale * CurveGain(L, curve, height);
	lua_pop(L, 1);
	if (FieldIsText(L, layer, "driver", "battle")) {
		const auto rate = ReadNumber(L, 1, "cueRate");
		const int driver = Field(L, 2, "battle_driver");
		const auto fullRate = ReadNumber(L, driver, "cues_per_s_full");
		lua_pop(L, 1);
		gain *= std::min(1.0f, rate / fullRate);
	}
	return gain;
}

void ProcessLayer(lua_State* L, int family, int id, lua_Number now, lua_Number height)
{
	const int layers = Field(L, 2, "layers");
	lua_pushvalue(L, id);
	lua_gettable(L, layers);
	const int layer = lua_gettop(L);
	const int next = Field(L, 1, "nextAt");
	lua_pushvalue(L, id);
	lua_gettable(L, next);
	if (lua_isnil(L, -1)) {
		constexpr float Stagger = 1.5f; // DESIGN: initial layer stagger in the original ambience mixer.
		const int target = Field(L, 1, "nextAt");
		const auto draw = CallNumber(L, 7);
		WriteLayerValue(L, target, id, now + draw * Stagger);
		lua_pop(L, 1);
	} else if (IsDue(L, -1)) {
		const auto gain = Gain(L, layer, height);
		WriteValue(L, 1, "gains", id, gain);
		constexpr float AudibleGain = 0.02f; // DESIGN: original ambience layer cutoff.
		if (gain >= AudibleGain) {
			lua_pushvalue(L, 8);
			lua_pushvalue(L, family);
			lua_pushvalue(L, id);
			lua_pushvalue(L, layer);
			lua_pushnumber(L, gain);
			lua_pushnumber(L, now);
			lua_call(L, 5, 1);
			const auto length = Number(L, -1);
			lua_pop(L, 1);
			const int target = Field(L, 1, "nextAt");
			const auto overlap = ReadNumber(L, 2, "fade_s");
			WriteLayerValue(L, target, id, now + length - overlap);
			lua_pop(L, 1);
		} else {
			constexpr float QuietRetry = 0.5f; // DESIGN: retry inaudible layers in half a second.
			WriteValue(L, 1, "nextAt", id, now + QuietRetry);
		}
	}
	lua_pop(L, 4);
}

void ProcessFamily(lua_State* L, int family, lua_Number now, lua_Number height)
{
	if (IsText(L, family, "common"))
		lua_getfield(L, 2, "common");
	else
		lua_pushnil(L);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		const int biomes = Field(L, 2, "biomes");
		lua_pushvalue(L, family);
		lua_gettable(L, biomes);
		lua_remove(L, biomes);
	}
	const int list = lua_gettop(L);
	if (lua_toboolean(L, list)) {
		luaL_checktype(L, list, LUA_TTABLE);
		for (int i = 1; ; ++i) {
			lua_rawgeti(L, list, i);
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}
			ProcessLayer(L, family, lua_gettop(L), now, height);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
}

} // namespace

int DuckMultiplier(lua_State* L)
{
	lua_settop(L, 3);
	const int rules = Field(L, 1, "rules");
	lua_pushvalue(L, 2);
	lua_gettable(L, rules);
	const int rule = lua_gettop(L);
	auto multiplier = 1.0f;
	if (lua_toboolean(L, rule) && ReadFlag(L, rule, "applies")) {
		const auto level = ReadNumber(L, 3, "level");
		if (!(level <= 0)) {
			constexpr float DecibelScale = 20.0f; // DESIGN: amplitude ratio uses 20 times log base 10.
			const auto db = ReadNumber(L, rule, "db");
			multiplier = math::pow(10.0f, db * level / DecibelScale);
		}
	}
	lua_pushnumber(L, multiplier);
	return 1;
}

int StepDuck(lua_State* L)
{
	lua_settop(L, 3);
	const auto now = Number(L, 3);
	constexpr float MaxDelta = 0.25f; // DESIGN: limit the duck envelope delta after pauses.
	const auto elapsed = std::min(MaxDelta, now - ReadNumber(L, 1, "last"));
	WriteNumber(L, 1, "last", now);
	if (now < ReadNumber(L, 1, "untilT")) {
		const auto level = ReadNumber(L, 1, "level");
		WriteNumber(L, 1, "level", std::min(1.0f, level + elapsed / ReadNumber(L, 2, "attack_s")));
	} else {
		const auto level = ReadNumber(L, 1, "level");
		WriteNumber(L, 1, "level", std::max(0.0f, level - elapsed / ReadNumber(L, 2, "release_s")));
	}
	return 0;
}

int HoldDuck(lua_State* L)
{
	lua_settop(L, 3);
	const auto until = ReadNumber(L, 1, "untilT");
	const auto now = CallNumber(L, 2);
	const auto duration = lua_toboolean(L, 3) ? Number(L, 3) : 1.0f; // DESIGN: original voice default.
	WriteNumber(L, 1, "untilT", std::max(until, now + duration));
	return 0;
}

int StepAmbience(lua_State* L)
{
	lua_settop(L, 8);
	luaL_checkstack(L, 16, "ambience layers");
	const auto now = Number(L, 3);
	lua_getfield(L, 1, "nextEval");
	const bool evaluate = IsDue(L, -1);
	lua_pop(L, 1);
	if (evaluate) {
		constexpr float EvalInterval = 1.0f; // DESIGN: sample water and cue rate once a second.
		constexpr float CueWeight = 0.5f; // DESIGN: same weight for the prior and newest cue rate.
		WriteNumber(L, 1, "nextEval", now + EvalInterval);
		lua_pushvalue(L, 4);
		lua_call(L, 0, 1);
		lua_setfield(L, 1, "waterNear");
		const auto priorRate = ReadNumber(L, 1, "cueRate");
		const auto count = CallNumber(L, 5);
		WriteNumber(L, 1, "cueRate", CueWeight * priorRate + CueWeight * (count - ReadNumber(L, 1, "rateBase")));
		WriteNumber(L, 1, "rateBase", CallNumber(L, 5));
	}
	const auto height = CallNumber(L, 6);
	const int biome = Field(L, 1, "biome");
	if (!lua_isnil(L, biome)) {
		ProcessFamily(L, biome, now, height);
		lua_pushliteral(L, "common");
		ProcessFamily(L, lua_gettop(L), now, height);
	}
	return 0;
}

int AmbienceBiome(lua_State* L)
{
	lua_settop(L, 2);
	luaL_checktype(L, 1, LUA_TTABLE);
	std::size_t size;
	const char* mapName = luaL_checklstring(L, 2, &size);
	const std::string_view name(mapName, size);
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		lua_pushvalue(L, -2);
		std::size_t length;
		const char* text = luaL_checklstring(L, -1, &length);
		const std::string_view full(text, length);
		const bool matches = full.substr(0, name.size()) == name || name.substr(0, full.size()) == full;
		lua_pop(L, 1);
		if (matches)
			return 1;
		lua_pop(L, 1);
	}
	lua_pushliteral(L, "neutral");
	return 1;
}

static void PushSpringMethod(lua_State* L, const char* name)
{
	lua_pushvalue(L, 2);
	lua_call(L, 0, 1);
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

int AmbienceWaterNear(lua_State* L)
{
	lua_settop(L, 2);
	lua_getfield(L, 1, "GetCameraState");
	lua_call(L, 0, 1);
	const int camera = lua_gettop(L);
	int x = 0;
	int z = 0;
	if (lua_toboolean(L, camera)) {
		x = Field(L, camera, "px");
		if (lua_toboolean(L, x))
			z = Field(L, camera, "pz");
	}
	if (z != 0 && lua_toboolean(L, z)) {
		x = Field(L, camera, "px");
		z = Field(L, camera, "pz");
	} else {
		PushSpringMethod(L, "GetCameraPosition");
		lua_call(L, 0, 3);
		x = lua_gettop(L) - 2;
		z = lua_gettop(L);
	}
	if (lua_toboolean(L, x) && lua_toboolean(L, z)) {
		const auto px = Number(L, x);
		const auto pz = Number(L, z);
		struct Point { float x; float z; };
		constexpr float ProbeDistance = 500.0f; // DESIGN: original ambience shore sampling distance.
		constexpr Point offsets[] = {
			{0, 0}, {ProbeDistance, 0}, {-ProbeDistance, 0}, {0, ProbeDistance}, {0, -ProbeDistance},
		};
		for (const auto& offset : offsets) {
			PushSpringMethod(L, "GetGroundHeight");
			lua_pushnumber(L, px + offset.x);
			lua_pushnumber(L, pz + offset.z);
			lua_call(L, 2, 1);
			bool submerged = false;
			if (lua_toboolean(L, -1)) {
				lua_pushnumber(L, 0);
				submerged = lua_lessthan(L, -2, -1);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			if (submerged) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

} // namespace KT1::Audio
