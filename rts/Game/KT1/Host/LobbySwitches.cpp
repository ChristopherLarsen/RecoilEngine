/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// T08: game start-script defaults from the same authored catalog as the native lobby ABI.

#include "Game/KT1/Host/LobbySwitches.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <json/json.h>

#include "Game/GameSetup.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/Exceptions.h"
#include "System/FileSystem/ArchiveLoader.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/Archives/IArchive.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"
#include "System/Option.h"

namespace KT1::LobbySwitches {
namespace {

constexpr const char* Catalog = "kt1_mod_options.json";
constexpr const char* SourceMarker = "kt1_mod_options.base.json";
constexpr const char* LegacyRoot = "ModOptions.lua";
constexpr const char* FragmentFolder = "gamedata/kt1/options/";
constexpr const char* OptionalHud[] = {"kt1_hudquick", "kt1_hudrangefilters"};
constexpr int MaxCatalogBytes = 1024 * 1024; // DESIGN: same bound as the packaged lobby options reader.

bool ReadReleasedCatalog(lua_State* L, Json::Value& rows)
{
	const bool rawAllowed = !CLuaHandle::GetHandleSynced(L) || CLuaHandle::GetDevMode();
	const std::string modes = rawAllowed ?
		SPRING_VFS_RAW_FIRST :
		CFileHandler::ForbidModes(SPRING_VFS_ZIP, SPRING_VFS_RAW SPRING_VFS_MENU);

	// A data-only game owns this route. Any visible Lua root or fragment, including
	// a changed member of the selected game itself, keeps the original reader.
	if (CFileHandler::FileExists(LegacyRoot, modes) ||
			!CFileHandler::DirList(FragmentFolder, "*.lua", modes, false).empty())
		return false;

	const auto owner = CFileHandler::GetArchiveContainingFile(SourceMarker, SPRING_VFS_MOD);
	if (gameSetup == nullptr || owner.empty() || owner != gameSetup->modName ||
			archiveScanner->GetArchiveData(owner).GetModType() != modtype::primary ||
			CFileHandler::GetArchiveContainingFile(Catalog, SPRING_VFS_MOD) != owner)
		return false;

	const auto name = archiveScanner->ArchiveFromName(owner);
	const auto path = archiveScanner->GetArchivePath(name);
	if (path.empty())
		return false;
	const std::unique_ptr<IArchive> archive(archiveLoader.OpenArchive(path + name));
	if (!archive)
		return false;
	const auto id = archive->FindFile(Catalog);
	if (id == archive->NumFiles())
		return false;

	std::string member;
	int size = 0;
	archive->FileInfo(id, member, size);
	std::vector<std::uint8_t> bytes;
	if (size <= 0 || size > MaxCatalogBytes || !archive->GetFile(id, bytes) ||
			bytes.size() != static_cast<std::size_t>(size))
		return false;

	Json::CharReaderBuilder strict;
	Json::CharReaderBuilder::strictMode(&strict.settings_);
	strict["allowTrailingCommas"] = false;
	const std::unique_ptr<Json::CharReader> reader(strict.newCharReader());
	std::string errors;
	const auto* text = reinterpret_cast<const char*>(bytes.data());
	if (!reader->parse(text, text + bytes.size(), &rows, &errors) || !rows.isArray() || rows.empty()) {
		LOG_L(L_WARNING, "[KT1 options] invalid start-script catalog %s: %s", Catalog, errors.c_str());
		return false;
	}

	// Use the same field and duplicate-key rules as Unitsync. Retain the original
	// strings below because the Lua helper does not case-fold its switch names.
	try {
		std::vector<Option> validated;
		option_parseOptionsFromJson(validated, rows, Catalog);
	} catch (const content_error& error) {
		LOG_L(L_WARNING, "[KT1 options] invalid start-script catalog %s: %s", Catalog, error.what());
		return false;
	}
	return true;
}

int Defaults(lua_State* L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}

void PushOptionalField(lua_State* L, const int table, const int key)
{
	if (!lua_toboolean(L, table)) {
		if (lua_type(L, table) == LUA_TBOOLEAN) {
			lua_pushboolean(L, false);
		} else {
			lua_pushnil(L);
		}
		return;
	}

	lua_pushvalue(L, key);
	lua_gettable(L, table);
}

void PushValue(lua_State* L, const int options, const int key)
{
	PushOptionalField(L, options, key);
	const int stored = lua_gettop(L);
	const int type = lua_type(L, stored);
	if (type != LUA_TNIL && (type != LUA_TSTRING || lua_objlen(L, stored) != 0)) {
		// Preserve Lua's exact value-to-text conversion, including decimal formatting.
		lua_getfield(L, lua_upvalueindex(2), "tostring");
		lua_insert(L, stored);
		lua_call(L, 1, 1);
		return;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, key);
	lua_gettable(L, lua_upvalueindex(1));
}

int Value(lua_State* L)
{
	lua_settop(L, 2); // DESIGN: (options, name), possibly omitted.
	PushValue(L, 1, 2);
	return 1;
}

bool Written(lua_State* L, const int key)
{
	PushOptionalField(L, 1, key);
	const bool supplied = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return supplied;
}

bool ExplicitHud(lua_State* L, const int key)
{
	PushOptionalField(L, 2, key);
	bool valid = false;
	switch (lua_type(L, -1)) {
		case LUA_TNUMBER: {
			const lua_Number number = lua_tonumber(L, -1);
			valid = number == 0 || number == 1;
			break;
		}
		case LUA_TSTRING: {
			size_t size;
			const char* text = lua_tolstring(L, -1, &size);
			valid = size == 1 && (text[0] == '0' || text[0] == '1');
			break;
		}
	}
	lua_pop(L, 1);
	return valid;
}

int Lines(lua_State* L)
{
	lua_settop(L, 3); // DESIGN: (already written, options, explicit HUD only).
	lua_newtable(L);
	const int keys = lua_gettop(L);
	int count = 0;
	if (!lua_toboolean(L, 3)) {
		lua_getfield(L, lua_upvalueindex(2), "pairs");
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_call(L, 1, 3);
		const int control = lua_gettop(L);
		const int state = control - 1;
		const int iterator = control - 2;
		while (true) {
			lua_pushvalue(L, iterator);
			lua_pushvalue(L, state);
			lua_pushvalue(L, control);
			lua_call(L, 2, 1);
			if (lua_isnil(L, -1))
				break;
			lua_replace(L, control);
			if (!Written(L, control)) {
				lua_pushvalue(L, control);
				lua_rawseti(L, keys, ++count);
			}
		}
		lua_settop(L, keys);
	}
	for (const auto* name : OptionalHud) {
		lua_pushstring(L, name);
		if (ExplicitHud(L, keys + 1) && !Written(L, keys + 1)) {
			// The original also appends this key when an external catalog declared it.
			lua_rawseti(L, keys, ++count);
		} else {
			lua_pop(L, 1);
		}
	}

	lua_getfield(L, lua_upvalueindex(2), "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, keys);
	lua_call(L, 1, 0);

	lua_createtable(L, count, 0);
	const int lines = lua_gettop(L);
	for (int i = 1; i <= count; ++i) {
		lua_pushliteral(L, "\t\t");
		lua_rawgeti(L, keys, i);
		lua_pushliteral(L, "=");
		lua_getfield(L, lua_upvalueindex(3), "Value");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, lines + 2);
		lua_call(L, 2, 1);
		lua_pushliteral(L, ";");
		lua_concat(L, 5);
		lua_rawseti(L, lines, i);
	}
	return 1;
}

int New(lua_State* L)
{
	Json::Value rows;
	if (!ReadReleasedCatalog(L, rows))
		return 0;

	// VFS.Include inherits its caller's environment. The module's built-ins must
	// resolve there even when the widget or gadget has its own global bindings.
	if (lua_istable(L, 1)) {
		lua_pushvalue(L, 1);
	} else {
		lua_pushvalue(L, LUA_GLOBALSINDEX);
	}
	const int environment = lua_gettop(L);
	lua_newtable(L);
	const int defaults = lua_gettop(L);
	for (const auto& row : rows) {
		if (!row.isObject() || !row["key"].isString() || !row["type"].isString())
			return 0;
		if (row["type"].asString() != "bool")
			continue;
		const auto key = row["key"].asString();
		if (key.rfind("kt1_", 0) != 0 && key.rfind("unitpass_", 0) != 0)
			continue;
		const auto& value = row["def"];
		if (!value.isNull() && !value.isBool())
			return 0;
		lua_pushlstring(L, key.data(), key.size());
		lua_pushstring(L, value.isBool() && value.asBool() ? "1" : "0");
		lua_rawset(L, defaults);
	}

	lua_createtable(L, 0, 3);
	const int module = lua_gettop(L);
	const auto member = [&](const char* name, const lua_CFunction action) {
		lua_pushvalue(L, defaults);
		lua_pushvalue(L, environment);
		lua_pushvalue(L, module);
		lua_pushcclosure(L, action, 3);
		lua_setfield(L, module, name);
	};
	member("Defaults", Defaults);
	member("Value", Value);
	member("Lines", Lines);
	LOG("[KT1 options] native start-script switches from %s", Catalog);
	return 1;
}

} // namespace

void PushLua(lua_State* L)
{
	lua_pushliteral(L, "LobbySwitches");
	lua_newtable(L);
	LuaPushRawNamedCFunc(L, "New", New);
	lua_rawset(L, -3);
}

} // namespace KT1::LobbySwitches
