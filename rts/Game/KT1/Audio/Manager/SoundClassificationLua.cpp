// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SoundClassificationLua.h"

#include "lib/lua/include/LuaInclude.h"

#include <string_view>

namespace KT1::Audio {
namespace {

constexpr int Catalog = 1;
constexpr int Unit = 2;
constexpr int PrefixList = 3;
constexpr int CoarseFamilies = 4;

int Field(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	return lua_gettop(L);
}

void SetText(lua_State* L, int table, const char* key, const char* value)
{
	lua_pushstring(L, value);
	lua_setfield(L, table, key);
}

bool Flag(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	const bool value = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return value;
}

std::string_view Text(lua_State* L, int value)
{
	std::size_t size;
	const char* data = luaL_checklstring(L, value, &size);
	return std::string_view(data, size);
}

bool IsText(lua_State* L, int value, std::string_view text)
{
	return lua_type(L, value) == LUA_TSTRING && Text(L, value) == text;
}

bool FieldIs(lua_State* L, int table, const char* key, std::string_view text)
{
	lua_getfield(L, table, key);
	const bool matches = IsText(L, -1, text);
	lua_pop(L, 1);
	return matches;
}

void PushFieldOrTable(lua_State* L, int table, const char* key)
{
	lua_getfield(L, table, key);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
}

void ArrayElement(lua_State* L, int array, int index)
{
	lua_pushinteger(L, index);
	lua_gettable(L, array);
}

bool WeaponClassIs(lua_State* L, std::string_view type)
{
	PushFieldOrTable(L, 1, "customParams");
	const bool matches = FieldIs(L, lua_gettop(L), "fx_class", type);
	lua_pop(L, 1);
	return matches;
}

const char* WeaponVariant(lua_State* L, int type)
{
	if (WeaponClassIs(L, "rail")) return "rail";
	if (WeaponClassIs(L, "bomb")) return "bomb"; // DESIGN: released bomb cue.
	PushFieldOrTable(L, 1, "customParams");
	const int params = lua_gettop(L);
	lua_getfield(L, params, "fx_variant");
	lua_remove(L, params);
	const int variant = lua_gettop(L);
	if (IsText(L, variant, "rocket") || IsText(L, variant, "guided")) return "missile";
	if (IsText(L, variant, "antiair") || IsText(L, variant, "light")) return "light";
	if (IsText(L, variant, "longrange") || IsText(L, variant, "artillery")) return "heavy";
	if (IsText(L, variant, "fieldgun") || IsText(L, variant, "mortar") || IsText(L, variant, "heavy")) return "medium";
	if (IsText(L, type, "BeamLaser") || IsText(L, type, "LightningCannon")) return "beam";
	if (IsText(L, type, "TorpedoLauncher")) return "torpedo";
	if (IsText(L, type, "MissileLauncher") || IsText(L, type, "StarburstLauncher") || IsText(L, type, "LaserCannon")) return "missile";
	if (!Flag(L, 1, "damages"))
		return "light";
	const int damages = Field(L, 1, "damages");
	ArrayElement(L, damages, 0);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 2);
		const int defaults = Field(L, 1, "damages");
		lua_getfield(L, defaults, "default");
	}
	if (!lua_toboolean(L, -1))
		return "light";
	const int damage = lua_gettop(L);
	lua_pushnumber(L, 40); // PLACEHOLDER: released light-weapon threshold.
	if (lua_lessthan(L, damage, -1))
		return "light";
	lua_pushnumber(L, 300); // PLACEHOLDER: released medium-weapon threshold.
	return lua_lessthan(L, damage, -1) ? "medium" : "heavy";
}

} // namespace

int ClassifySoundWeapon(lua_State* L)
{
	lua_settop(L, 1);
	if (!lua_toboolean(L, 1)) {
		lua_pushliteral(L, "medium");
		return 1;
	}
	const int type = Field(L, 1, "type");
	lua_pushstring(L, WeaponVariant(L, type));
	return 1;
}

} // namespace KT1::Audio
