// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "MappedCueLua.h"

#include "MappedCueCatalog.h"
#include "SoundManifest.h"
#include "System/Log/ILog.h"
#include "lib/lua/include/LuaInclude.h"

#include <array>
#include <cmath>
#include <new>
#include <utility>

namespace KT1::Audio {
namespace {

constexpr char CatalogType[] = "KT1.MappedCueCatalog";

struct CatalogHandle {
	MappedCueCatalog* catalog;
};

int DeleteCatalog(lua_State* L)
{
	auto* handle = static_cast<CatalogHandle*>(luaL_checkudata(L, 1, CatalogType));
	delete std::exchange(handle->catalog, nullptr);
	return 0;
}

int Unsupported(lua_State* L)
{
	lua_pushboolean(L, false);
	return 1;
}

int PickMappedCue(lua_State* L)
{
	auto* handle = static_cast<CatalogHandle*>(lua_touserdata(L, lua_upvalueindex(1)));
	if (handle == nullptr || handle->catalog == nullptr || lua_type(L, 1) != LUA_TSTRING || !lua_isfunction(L, 9))
		return Unsupported(L);

	// Query args are strings or absent. Fall back before drawing if a legacy caller supplies another type.
	std::array<std::optional<std::string_view>, 8> text;
	for (std::size_t i = 0; i < text.size(); ++i) {
		const int arg = static_cast<int>(i + 1);
		const int type = lua_type(L, arg);
		if (type == LUA_TSTRING) {
			std::size_t size;
			const char* value = lua_tolstring(L, arg, &size);
			text[i] = std::string_view(value, size);
		} else if (!lua_isnoneornil(L, arg) && !(type == LUA_TBOOLEAN && !lua_toboolean(L, arg))) {
			return Unsupported(L);
		}
	}

	bool callFailed = false;
	{
		const CueQuery query{*text[0], {text[1], text[2], text[3]}, text[4], text[5], text[6], text[7]};
		const auto choose = [&](std::size_t count) -> std::optional<std::size_t> {
			if (callFailed)
				return std::nullopt;
			lua_pushvalue(L, 9);
			lua_pushinteger(L, static_cast<lua_Integer>(count));
			if (lua_pcall(L, 1, 1, 0) != 0) {
				callFailed = true;
				return std::nullopt;
			}
			const auto draw = lua_tonumber(L, -1);
			const bool invalidDraw = lua_type(L, -1) != LUA_TNUMBER || !(draw >= 1 && draw <= count)
				|| std::floor(draw) != draw;
			lua_pop(L, 1);
			if (invalidDraw)
				return std::nullopt;
			return static_cast<std::size_t>(draw) - 1;
		};
		const auto selected = SelectMappedCue(handle->catalog->cues, handle->catalog->overrides, query, choose);
		if (!callFailed) {
			lua_pushboolean(L, true);
			if (!selected)
				return 1;
			if (selected->item)
				lua_pushlstring(L, selected->item->data(), selected->item->size());
			else
				lua_pushnil(L);
			lua_pushlstring(L, selected->key.data(), selected->key.size());
			return 3;
		}
	}
	// Propagate a random function error after the native selection objects are out of scope.
	return lua_error(L);
}

} // namespace

int NewMappedCuePicker(lua_State* L, bool design)
{
	auto manifest = ReadArchivedSoundManifest(design);
	if (!manifest)
		return 0;
	auto parsed = ReadMappedCueCatalog(manifest->root);
	if (!parsed)
		return 0;

	if (luaL_newmetatable(L, CatalogType)) {
		lua_pushcfunction(L, DeleteCatalog);
		lua_setfield(L, -2, "__gc");
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "__metatable");
	}
	lua_pop(L, 1);
	auto* memory = lua_newuserdata(L, sizeof(CatalogHandle));
	auto* handle = new (memory) CatalogHandle{nullptr};
	luaL_getmetatable(L, CatalogType);
	lua_setmetatable(L, -2);
	handle->catalog = new MappedCueCatalog(std::move(*parsed));
	LOG("[KT1] mapped sound catalog: %s", manifest->path.c_str());
	lua_pushcclosure(L, PickMappedCue, 1);
	return 1;
}

} // namespace KT1::Audio
