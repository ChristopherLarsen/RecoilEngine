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

struct CueCatalog {
	MappedCueCatalog mapped;
	std::optional<DefaultCueCatalog> defaults;
};

struct CatalogHandle {
	CueCatalog* catalog;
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

bool ReadText(lua_State* L, int arg, std::optional<std::string_view>& text)
{
	const int type = lua_type(L, arg);
	if (type == LUA_TSTRING) {
		std::size_t size;
		const char* value = lua_tolstring(L, arg, &size);
		text = std::string_view(value, size);
		return true;
	}
	return lua_isnoneornil(L, arg) || (type == LUA_TBOOLEAN && !lua_toboolean(L, arg));
}

void PushText(lua_State* L, std::optional<std::string_view> text)
{
	if (text)
		lua_pushlstring(L, text->data(), text->size());
	else
		lua_pushnil(L);
}

int PickMappedCue(lua_State* L)
{
	auto* handle = static_cast<CatalogHandle*>(lua_touserdata(L, lua_upvalueindex(1)));
	if (handle == nullptr || handle->catalog == nullptr || lua_type(L, 1) != LUA_TSTRING || !lua_isfunction(L, 9))
		return Unsupported(L);

	// Query args are strings or absent. Fall back before drawing if a legacy caller supplies another type.
	std::array<std::optional<std::string_view>, 8> text;
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (!ReadText(L, static_cast<int>(i + 1), text[i]))
			return Unsupported(L);
	}
	const auto& defaults = handle->catalog->defaults;
	const EventSoundChoices* eventChoices = nullptr;
	std::optional<std::string_view> plainFamily;
	if (defaults) {
		if (!text[4] || !ReadText(L, 10, plainFamily))
			return Unsupported(L);
		const auto event = defaults->events.find(*text[0]);
		if (event == defaults->events.end())
			return Unsupported(L);
		eventChoices = &event->second;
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
		const auto& mapped = handle->catalog->mapped;
		const auto selected = SelectMappedCue(mapped.cues, mapped.overrides, query, choose);
		if (!callFailed && defaults) {
			const bool fromCue = selected && selected->item;
			std::optional<ResolvedSoundItem> item;
			if (fromCue) {
				const auto& name = *selected->item;
				item = ResolvedSoundItem{name, defaults->items.count(name) ? selected->item : std::nullopt};
			} else {
				item = SelectDefaultSound(*eventChoices, defaults->items, plainFamily, query.variant, *query.faction, choose);
			}
			if (!callFailed) {
				if (item)
					item = ApplySoundPitch(std::move(*item), defaults->items, defaults->pitch, *query.faction, query.unitName);
				lua_pushboolean(L, true);
				PushText(L, item ? std::optional<std::string_view>(item->name) : std::nullopt);
				PushText(L, selected ? std::optional<std::string_view>(selected->key) : std::nullopt);
				lua_pushstring(L, fromCue ? "cue" : "event");
				PushText(L, item && item->metadata ? std::optional<std::string_view>(*item->metadata) : std::nullopt);
				return 5;
			}
		}
		if (!callFailed) {
			lua_pushboolean(L, true);
			if (!selected)
				return 1;
			PushText(L, selected->item);
			PushText(L, selected->key);
			return 3;
		}
	}
	// Propagate a random function error after the native selection objects are out of scope.
	return lua_error(L);
}

int NewCuePicker(lua_State* L, bool design, bool complete)
{
	auto manifest = ReadArchivedSoundManifest(design);
	if (!manifest)
		return 0;
	auto parsed = ReadMappedCueCatalog(manifest->root);
	if (!parsed)
		return 0;
	std::optional<DefaultCueCatalog> defaults;
	if (complete) {
		defaults = ReadDefaultCueCatalog(manifest->root);
		if (!defaults)
			return 0;
	}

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
	handle->catalog = new CueCatalog{std::move(*parsed), std::move(defaults)};
	if (complete) {
		LOG("[KT1] complete sound catalog: %s", manifest->path.c_str());
	}
	LOG("[KT1] mapped sound catalog: %s", manifest->path.c_str());
	lua_pushcclosure(L, PickMappedCue, 1);
	return 1;
}

} // namespace

int NewMappedCuePicker(lua_State* L, bool design) { return NewCuePicker(L, design, false); }
int NewCompleteCuePicker(lua_State* L, bool design) { return NewCuePicker(L, design, true); }

} // namespace KT1::Audio
