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

bool IsInList(lua_State* L, int families, const char* key, int value)
{
	const int options = Field(L, families, key);
	luaL_checktype(L, options, LUA_TTABLE);
	for (int i = 1; ; ++i) {
		lua_rawgeti(L, options, i);
		const bool end = lua_isnil(L, -1);
		const bool matches = !end && lua_equal(L, -1, value);
		lua_pop(L, 1);
		if (end || matches) {
			lua_pop(L, 1);
			return matches;
		}
	}
}

void SetFactionPrefix(lua_State* L, int classification)
{
	luaL_checktype(L, PrefixList, LUA_TTABLE);
	for (int i = 1; ; ++i) {
		lua_rawgeti(L, PrefixList, i);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		const int item = lua_gettop(L);
		const auto name = Text(L, Field(L, Unit, "name"));
		ArrayElement(L, item, 1);
		const auto prefix = Text(L, -1);
		if (name.substr(0, prefix.size()) == prefix) {
			ArrayElement(L, item, 2);
			lua_setfield(L, classification, "faction");
			lua_pop(L, 3);
			return;
		}
		lua_pop(L, 3);
	}
}

bool UnitIsStationary(lua_State* L)
{
	lua_getfield(L, Unit, "speed");
	const bool stationary = !lua_toboolean(L, -1) || (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 0);
	lua_pop(L, 1);
	return stationary;
}

bool HasWeapons(lua_State* L)
{
	const int weapons = Field(L, Unit, "weapons");
	bool armed = false;
	if (lua_toboolean(L, weapons)) {
		const int type = lua_type(L, weapons);
		if (type == LUA_TTABLE || type == LUA_TSTRING) {
			armed = lua_objlen(L, weapons) > 0;
		} else {
			if (!luaL_getmetafield(L, weapons, "__len"))
				return luaL_error(L, "attempt to get length of weapon list");
			lua_pushvalue(L, weapons);
			lua_pushnil(L); // Lua's unary length metamethod receives a nil second operand.
			lua_call(L, 2, 1);
			lua_pushnumber(L, 0);
			armed = lua_lessthan(L, -1, -2);
			lua_pop(L, 2);
		}
	}
	lua_pop(L, 1);
	return armed;
}

bool UnitUsesShipMovement(lua_State* L)
{
	if (Flag(L, Unit, "floatOnWater"))
		return true;
	lua_getfield(L, Unit, "moveDef");
	const bool present = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!present)
		return false;
	const int movement = Field(L, Unit, "moveDef");
	const bool ship = FieldIs(L, movement, "type", "ship");
	lua_pop(L, 1);
	return ship;
}

bool UnitIsLarge(lua_State* L)
{
	lua_getfield(L, Unit, "health");
	lua_pushnumber(L, 2000); // PLACEHOLDER: original unit sound size split.
	const bool large = lua_toboolean(L, -2) && (lua_lessthan(L, -1, -2) || lua_equal(L, -1, -2));
	lua_pop(L, 2);
	return large;
}

struct Class {
	const char* family = "land";
	const char* variant = "small";
};

Class CoarseClass(lua_State* L, int params)
{
	if (FieldIs(L, params, "command_unit", "1"))
		return {"commander", "big"};
	if (Flag(L, Unit, "canFly"))
		return {"air", UnitIsLarge(L) ? "big" : "small"};
	if (Flag(L, Unit, "isFactory") || FieldIs(L, params, "plant", "1"))
		return {"factory", "structure"};
	if (Flag(L, Unit, "isBuilding") || UnitIsStationary(L))
		return {FieldIs(L, params, "defence", "1") || HasWeapons(L) ? "defence" : "structure", "structure"};
	const char* family = Flag(L, Unit, "isBuilder") ? "builder" : UnitUsesShipMovement(L) ? "naval" : "land";
	return {family, UnitIsLarge(L) ? "big" : "small"};
}

int EcoTokens(lua_State* L, std::string_view rest, int tokens)
{
	int count = 0;
	while (!rest.empty()) {
		const auto stop = rest.find('-');
		const auto part = rest.substr(0, stop);
		if (!part.empty()) {
			lua_pushlstring(L, part.data(), part.size());
			lua_rawseti(L, tokens, ++count);
		}
		if (stop == std::string_view::npos)
			break;
		rest.remove_prefix(stop + 1);
	}
	return count;
}

int ApplyEcoFaction(lua_State* L, int classification, int families, int tokens, int count)
{
	lua_rawgeti(L, tokens, count);
	if (!lua_isnil(L, -1) && lua_objlen(L, -1) == 1) {
		const int factions = Field(L, families, "factions");
		lua_pushvalue(L, factions - 1);
		lua_gettable(L, factions);
		if (lua_toboolean(L, -1)) {
			lua_setfield(L, classification, "faction");
			lua_pop(L, 2);
			return count - 1;
		}
		lua_pop(L, 2);
	}
	lua_pop(L, 1);
	return count;
}

bool FindEcoArchetype(lua_State* L, int classification, int families, int tokens, int count)
{
	if (count == 0)
		return false;
	const int classes = Field(L, families, "classes");
	for (int length = count; length > 0; --length) {
		luaL_Buffer key;
		luaL_buffinit(L, &key);
		for (int i = 1; i <= length; ++i) {
			if (i > 1)
				luaL_addchar(&key, '-');
			lua_rawgeti(L, tokens, i);
			luaL_addvalue(&key);
		}
		luaL_pushresult(&key);
		lua_gettable(L, classes);
		if (lua_toboolean(L, -1)) {
			const int match = lua_gettop(L);
			ArrayElement(L, match, 1);
			ArrayElement(L, match, 2);
			lua_setfield(L, classification, "arch");
			lua_setfield(L, classification, "cueFamily");
			lua_pop(L, 2);
			return true;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return false;
}

const char* ArchVoice(lua_State* L, int arch)
{
	if (IsText(L, arch, "mobile_ground")) return "land";
	if (IsText(L, arch, "mobile_air")) return "air";
	if (IsText(L, arch, "mobile_naval")) return "naval";
	if (IsText(L, arch, "engineer")) return "engineer";
	return nullptr;
}

void ApplyEcoTraits(lua_State* L, int classification, int params, Class& result)
{
	const int families = Field(L, Catalog, "families");
	const int code = Field(L, params, "eco_code");
	if (!lua_toboolean(L, code) || !lua_toboolean(L, families)) {
		lua_pop(L, 2);
		return;
	}
	lua_getfield(L, code, "match");
	lua_pushvalue(L, code);
	lua_pushliteral(L, "^T(%d)%-(.+)$");
	lua_call(L, 2, 2);
	const int tier = lua_gettop(L) - 1;
	const auto rest = lua_toboolean(L, -1) ? Text(L, -1) : std::string_view{};
	lua_newtable(L);
	const int tokens = lua_gettop(L);
	const int count = ApplyEcoFaction(L, classification, families, tokens, EcoTokens(L, rest, tokens));
	if (FindEcoArchetype(L, classification, families, tokens, count)) {
		const int arch = Field(L, classification, "arch");
		if (lua_toboolean(L, arch)) {
			if (IsInList(L, families, "one_band_arch", arch)) {
				lua_pushliteral(L, "s");
			} else {
				const int sizes = Field(L, families, "tier_size");
				lua_pushliteral(L, "T");
				lua_pushvalue(L, tier);
				lua_concat(L, 2);
				lua_gettable(L, sizes);
				lua_remove(L, sizes);
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					lua_pushliteral(L, "s");
				}
			}
			const bool large = IsText(L, -1, "l") || IsText(L, -1, "c");
			lua_setfield(L, classification, "cueSize");
			const bool structure = IsInList(L, families, "struct_arch", arch);
			result.variant = structure ? "structure" : large ? "big" : "small";
			if (const char* voice = structure ? "structure" : ArchVoice(L, arch))
				SetText(L, classification, "voiceKind", voice);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 5);
}

void FillFallbackTraits(lua_State* L, int classification, int params, const Class& result)
{
	const std::string_view family = result.family;
	const std::string_view variant = result.variant;
	const bool coarse = !Flag(L, params, "sound_family") && !Flag(L, classification, "cueFamily");
	lua_getfield(L, params, "sound_family");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, classification, "cueFamily");
	}
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, CoarseFamilies, result.family);
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "land_tank");
		}
	}
	lua_setfield(L, classification, "cueFamily");
	lua_pushboolean(L, coarse);
	lua_setfield(L, classification, "coarse");

	lua_getfield(L, params, "sound_size");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, classification, "cueSize");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushstring(L, family == "commander" ? "c" : variant == "big" ? "l" : "s");
		}
	}
	lua_setfield(L, classification, "cueSize");
	if (!Flag(L, classification, "voiceKind")) {
		const char* voice = "land";
		if (family == "commander") voice = "commander";
		else if (family == "air") voice = "air";
		else if (family == "naval") voice = "naval";
		else if (family == "builder") voice = "engineer";
		else if (family == "structure" || family == "defence" || family == "factory") voice = "structure";
		SetText(L, classification, "voiceKind", voice);
	}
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

int ClassifySoundUnit(lua_State* L)
{
	lua_settop(L, 4);
	luaL_checkstack(L, 20, "sound category");
	lua_createtable(L, 0, 7);
	const int classification = lua_gettop(L);
	const int palettes = Field(L, Catalog, "palettes");
	lua_getfield(L, palettes, "default");
	lua_setfield(L, classification, "faction");
	lua_pop(L, 1);
	Class result;
	if (lua_toboolean(L, Unit)) {
		SetFactionPrefix(L, classification);
		PushFieldOrTable(L, Unit, "customParams");
		const int params = lua_gettop(L);
		result = CoarseClass(L, params);
		ApplyEcoTraits(L, classification, params, result);
		FillFallbackTraits(L, classification, params, result);
		lua_pop(L, 1);
	}
	SetText(L, classification, "family", result.family);
	SetText(L, classification, "variant", result.variant);
	return 1;
}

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
