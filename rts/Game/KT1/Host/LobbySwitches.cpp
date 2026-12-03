/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// T08: game start-script defaults from the same authored catalog as the native lobby ABI.

#include "Game/KT1/Host/LobbySwitches.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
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
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"
#include "System/Option.h"
#include "System/SpringRegex.h"
#include "System/StringUtil.h"

namespace KT1::LobbySwitches {
namespace {

constexpr const char* Catalog = "kt1_mod_options.json";
constexpr const char* SourceMarker = "kt1_mod_options.base.json";
constexpr const char* LegacyRoot = "ModOptions.lua";
constexpr const char* FragmentFolder = "gamedata/kt1/options/";
constexpr const char* OptionalHud[] = {"kt1_hudquick", "kt1_hudrangefilters"};
constexpr int MaxCatalogBytes = 1024 * 1024; // DESIGN: same bound as the packaged lobby options reader.

// Coroutines share a Lua registry. Other handles and OS threads do not.
struct ReadScope { const void* vm; const ReadScope* previous; };
thread_local const ReadScope* optionRead = nullptr;

bool HasDataOnlyGame()
{
	if (gameSetup == nullptr || vfsHandler == nullptr)
		return false;
	const auto& owner = gameSetup->modName;
	if (!vfsHandler->FileExistsInArchive(SourceMarker, owner, CVFSHandler::Mod) ||
			!vfsHandler->FileExistsInArchive(Catalog, owner, CVFSHandler::Mod) ||
			vfsHandler->FileExistsInArchive(LegacyRoot, owner, CVFSHandler::Mod) ||
			archiveScanner->GetArchiveData(owner).GetModType() != modtype::primary)
		return false;
	// The option index can contain projections from any primary. Only this
	// game's authored data may participate in its start-script defaults.
	for (const auto& name: vfsHandler->GetAllArchiveNames()) {
		if (name != owner && archiveScanner->GetArchiveData(name).GetModType() == modtype::primary)
			return false;
	}
	return true;
}

bool HasPhysicalOptions(lua_State* L)
{
	const bool rawAllowed = !CLuaHandle::GetHandleSynced(L) || CLuaHandle::GetDevMode();
	const std::string modes = rawAllowed ? SPRING_VFS_RAW_FIRST :
		CFileHandler::ForbidModes(SPRING_VFS_ZIP, SPRING_VFS_RAW SPRING_VFS_MENU);
	return CFileHandler::FileExists(LegacyRoot, modes) ||
		!CFileHandler::DirList(FragmentFolder, "*.lua", modes, false).empty();
}

bool ReadReleasedCatalog(Json::Value& rows)
{
	const auto& owner = gameSetup->modName;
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

	const auto size = archive->FileSize(id);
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

// Each instance has one shared loader. Value and HUD-only Lines do not touch
// the archive when their inputs already supply the requested switches.
void PushDefaults(lua_State* L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 0, 1);
}

int Defaults(lua_State* L)
{
	PushDefaults(L);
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
	PushDefaults(L);
	lua_pushvalue(L, key);
	lua_gettable(L, -2);
	lua_remove(L, -2);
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

// Run the actual environment's iterator. Keep row references so a later add-on
// can edit a row returned by an earlier fragment before defaults are collected.
template<class Body>
void ForEach(lua_State* L, int ipairs, int list, Body body)
{
	const int top = lua_gettop(L);
	lua_pushvalue(L, ipairs);
	lua_pushvalue(L, list);
	lua_call(L, 1, 3);
	const int iterator = top + 1, state = top + 2, control = top + 3;
	for (;;) {
		lua_pushvalue(L, iterator);
		lua_pushvalue(L, state);
		lua_pushvalue(L, control);
		lua_call(L, 2, 2);
		if (lua_isnil(L, control + 1))
			break;
		lua_pushvalue(L, control + 1);
		lua_replace(L, control);
		body(control + 1, control + 2);
		lua_settop(L, control);
	}
	lua_settop(L, top);
}

int Lines(lua_State* L)
{
	lua_settop(L, 3); // DESIGN: (already written, options, explicit HUD only).
	lua_newtable(L);
	const int keys = lua_gettop(L);
	int count = 0;
	if (!lua_toboolean(L, 3)) {
		lua_getfield(L, lua_upvalueindex(2), "pairs");
		PushDefaults(L);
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
	lua_getfield(L, lua_upvalueindex(2), "ipairs");
	ForEach(L, lua_gettop(L), lua_upvalueindex(4), [&](int, int key) {
		if (ExplicitHud(L, key) && !Written(L, key)) {
			// An external catalog can also declare the explicit HUD key.
			lua_pushvalue(L, key);
			lua_rawseti(L, keys, ++count);
		}
	});
	lua_pop(L, 1);

	lua_getfield(L, lua_upvalueindex(2), "table");
	lua_getfield(L, -1, "sort");
	lua_remove(L, -2);
	lua_pushvalue(L, keys);
	lua_call(L, 1, 0);

	lua_createtable(L, count, 0);
	const int lines = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(2), "ipairs");
	ForEach(L, lua_gettop(L), keys, [&](int index, int key) {
		lua_pushvalue(L, index);
		lua_pushliteral(L, "\t\t");
		lua_pushvalue(L, key);
		lua_pushliteral(L, "=");
		lua_getfield(L, lua_upvalueindex(3), "Value");
		lua_pushvalue(L, 2);
		lua_pushvalue(L, key);
		lua_call(L, 2, 1);
		lua_pushliteral(L, ";");
		lua_concat(L, 5);
		lua_settable(L, lines);
	});
	lua_settop(L, lines);
	return 1;
}

bool ReadDefaults(std::map<std::string, std::string>& defaults)
{
	Json::Value rows;
	if (!ReadReleasedCatalog(rows))
		return false;
	for (const auto& row : rows) {
		if (!row.isObject() || !row["key"].isString() || !row["type"].isString())
			return false;
		if (row["type"].asString() != "bool")
			continue;
		const auto key = row["key"].asString();
		if (key.rfind("kt1_", 0) != 0 && key.rfind("unitpass_", 0) != 0)
			continue;
		const auto& value = row["def"];
		if (!value.isNull() && !value.isBool())
			return false;
		defaults[key] = value.isBool() && value.asBool() ? "1" : "0";
	}
	return true;
}

bool PushFlatDefaults(lua_State* L)
{
	std::map<std::string, std::string> defaults;
	if (!ReadDefaults(defaults))
		return false;
	lua_newtable(L);
	for (const auto& [key, value] : defaults) {
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, value.data(), value.size());
		lua_rawset(L, -3); // DESIGN: the table is under the key and the value.
	}
	return true;
}

void GetMember(lua_State* L, int environment, const char* table, const char* field)
{
	lua_getfield(L, environment, table);
	lua_getfield(L, -1, field);
	lua_remove(L, -2);
}

void OrEmptyList(lua_State* L)
{
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
}

// LuaVFS assigns these chunks the same fenv it assigns an ordinary Include.
int FragmentRows(lua_State* L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}

int CanonicalRows(lua_State* L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	const int rows = lua_gettop(L);
	GetMember(L, LUA_ENVIRONINDEX, "VFS", "DirList");
	lua_pushstring(L, FragmentFolder);
	lua_pushliteral(L, "*.lua");
	lua_call(L, 2, 1);
	OrEmptyList(L);
	const int files = lua_gettop(L);
	GetMember(L, LUA_ENVIRONINDEX, "table", "sort");
	lua_pushvalue(L, files);
	lua_call(L, 1, 0);
	lua_getfield(L, LUA_ENVIRONINDEX, "ipairs");
	ForEach(L, lua_gettop(L), files, [&](int, int file) {
		lua_getfield(L, LUA_ENVIRONINDEX, "ipairs");
		const int ipairs = lua_gettop(L);
		GetMember(L, LUA_ENVIRONINDEX, "VFS", "Include");
		lua_pushvalue(L, file);
		lua_call(L, 1, 1);
		OrEmptyList(L);
		ForEach(L, ipairs, lua_gettop(L), [&](int, int row) {
			lua_pushvalue(L, row);
			lua_rawseti(L, rows, static_cast<int>(lua_objlen(L, rows)) + 1);
		});
	});
	lua_settop(L, rows);
	return 1;
}

// Consume a Lua value and compare it exactly as Lua's == to a string literal.
bool EqualText(lua_State* L, const char* value)
{
	lua_pushstring(L, value);
	const bool equal = lua_equal(L, -2, -1);
	lua_pop(L, 2);
	return equal;
}

bool KeyFinds(lua_State* L, int row, const char* pattern)
{
	lua_getfield(L, row, "key");
	lua_getfield(L, -1, "find");
	lua_insert(L, -2);
	lua_pushstring(L, pattern);
	lua_call(L, 2, 1);
	const bool found = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return found;
}

void CollectSwitch(lua_State* L, int environment, int row, int defaults)
{
	// A foreign row can compute its fields through __index. Evaluate each
	// occurrence in the same order as the released helper.
	lua_getfield(L, environment, "type");
	lua_pushvalue(L, row);
	lua_call(L, 1, 1);
	if (!EqualText(L, "table"))
		return;
	lua_getfield(L, row, "type");
	if (!EqualText(L, "bool"))
		return;
	lua_getfield(L, environment, "type");
	lua_getfield(L, row, "key");
	lua_call(L, 1, 1);
	if (!EqualText(L, "string") || !(KeyFinds(L, row, "^kt1_") || KeyFinds(L, row, "^unitpass_")))
		return;
	lua_getfield(L, row, "key");
	lua_getfield(L, row, "def");
	const bool enabled = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_pushstring(L, enabled ? "1" : "0");
	lua_settable(L, defaults);
}

int ReadMountedDefaults(lua_State* L)
{
	const int memo = lua_upvalueindex(1), environment = lua_upvalueindex(2);
	// The released helper calls pcall(VFS.Include, "ModOptions.lua"). The
	// Include binding itself chooses the default modes and the caller's fenv.
	lua_getfield(L, environment, "pcall");
	GetMember(L, environment, "VFS", "Include");
	lua_pushstring(L, LegacyRoot);
	lua_call(L, 2, 2);
	const int list = lua_gettop(L);
	lua_newtable(L);
	const int defaults = lua_gettop(L);
	// Publish after the protected root read but before filtering, just like the
	// helper. A failed Include caches empty; a row metamethod error propagates.
	lua_pushvalue(L, defaults);
	lua_rawseti(L, memo, 1);
	lua_getfield(L, environment, "ipairs");
	const int ipairs = lua_gettop(L);
	bool haveRows = lua_toboolean(L, list - 1);
	if (haveRows) {
		lua_getfield(L, environment, "type");
		lua_pushvalue(L, list);
		lua_call(L, 1, 1);
		haveRows = EqualText(L, "table") && lua_toboolean(L, list);
	}
	if (haveRows) {
		lua_pushvalue(L, list);
	} else {
		lua_newtable(L);
	}
	ForEach(L, ipairs, lua_gettop(L), [&](int, int row) { CollectSwitch(L, environment, row, defaults); });
	lua_settop(L, defaults);
	return 1;
}

// Probe table-valued __index chains without running any user code. Custom
// getters always take the real protected Include route. The bound is only a
// fast-path cutoff; Lua performs the actual lookup on fallback.
void PushStoredField(lua_State* L, int table, const char* key)
{
	const int top = lua_gettop(L);
	lua_pushvalue(L, table);
	for (int depth = 0; depth < 8 && lua_istable(L, -1); ++depth) {
		lua_pushstring(L, key);
		lua_rawget(L, -2);
		if (!lua_isnil(L, -1)) {
			lua_remove(L, -2);
			return;
		}
		lua_pop(L, 1);
		if (!lua_getmetatable(L, -1))
			break;
		lua_pushliteral(L, "__index");
		lua_rawget(L, -2);
		lua_remove(L, -2);
		lua_remove(L, -2);
	}
	lua_settop(L, top);
	lua_pushnil(L);
}

void PushBinding(lua_State* L, int env, const char* table, const char* field)
{
	if (table == nullptr) {
		PushStoredField(L, env, field);
	} else {
		PushStoredField(L, env, table);
		PushStoredField(L, -1, field);
		lua_remove(L, -2);
	}
}

struct Binding { const char* table; const char* field; };
constexpr Binding RootBindings[] = {
	{nullptr, "ipairs"}, {"table", "sort"}, {"VFS", "DirList"}, {"VFS", "Include"}
};
constexpr Binding HelperBindings[] = {
	{nullptr, "ipairs"}, {nullptr, "pcall"}, {nullptr, "type"}, {"VFS", "Include"}
};

bool Matches(lua_State* L, int env, int stock, const char* table, const char* field)
{
	PushBinding(L, env, table, field);
	lua_getfield(L, stock, field);
	const bool matches = lua_iscfunction(L, -1) && lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches;
}

bool HasStockBindings(lua_State* L, int environment, int stock)
{
	for (const auto& binding: HelperBindings) {
		if (!Matches(L, environment, stock, binding.table, binding.field))
			return false;
	}
	const int top = lua_gettop(L);
	lua_getfield(L, stock, "pcall");
	lua_getfenv(L, -1);
	lua_pushliteral(L, "__fenv");
	lua_rawget(L, -2);
	if (lua_isnil(L, -1))
		lua_pop(L, 1);
	const int root = lua_gettop(L);
	bool matches = lua_istable(L, root);
	for (const auto& binding: RootBindings)
		matches = matches && Matches(L, root, stock, binding.table, binding.field);
	// Each stock root Include validates its caller's __fenv. A bad proxy
	// must still produce the released protected error on the first fragment.
	if (matches) {
		lua_pushliteral(L, "__fenv");
		lua_rawget(L, root);
		matches = lua_isnil(L, -1) || lua_istable(L, -1);
	}
	// The released matcher invokes key:find on a Lua string.
	lua_pushliteral(L, "");
	if (matches && lua_getmetatable(L, -1)) {
		lua_pushliteral(L, "__index");
		lua_rawget(L, -2);
		matches = Matches(L, lua_gettop(L), stock, nullptr, "find");
	} else {
		matches = false;
	}
	lua_settop(L, top);
	return matches;
}

int LoadDefaults(lua_State* L)
{
	const int memo = lua_upvalueindex(1), environment = lua_upvalueindex(2);
	lua_rawgeti(L, memo, 1);
	if (!lua_isnil(L, -1))
		return 1;
	lua_pop(L, 1);
	const bool selected = HasDataOnlyGame();
	const bool mixed = selected && (!HasStockBindings(L, environment, lua_upvalueindex(3)) || HasPhysicalOptions(L));
	if (selected && !mixed && PushFlatDefaults(L)) {
		lua_pushvalue(L, -1);
		lua_rawseti(L, memo, 1);
		LOG("[KT1 options] native start-script switches from %s", Catalog);
		return 1;
	}

	lua_pushvalue(L, memo);
	lua_pushvalue(L, environment);
	lua_pushcclosure(L, ReadMountedDefaults, 2);
	// A row or iterator can perform more includes while the helper filters the
	// root's return value. Protect the whole operation so errors unwind its scope.
	const ReadScope scope {lua_topointer(L, LUA_REGISTRYINDEX), optionRead};
	if (mixed)
		optionRead = &scope;
	const int error = lua_pcall(L, 0, 1, 0);
	optionRead = scope.previous;
	if (error != 0)
		return lua_error(L);
	if (mixed)
		LOG("[KT1 options] native start-script switches from mounted option files");
	return 1;
}

int New(lua_State* L)
{
	if (!HasDataOnlyGame())
		return 0;

	if (lua_istable(L, 1)) {
		lua_pushvalue(L, 1);
	} else {
		lua_pushvalue(L, LUA_GLOBALSINDEX);
	}
	const int environment = lua_gettop(L);
	lua_newtable(L); // private memo shared by this module's methods
	lua_pushvalue(L, environment);
	lua_pushvalue(L, lua_upvalueindex(1)); // bindings captured before user Lua
	lua_pushcclosure(L, LoadDefaults, 3);
	const int loader = lua_gettop(L);

	lua_newtable(L);
	const int hud = lua_gettop(L);
	int index = 0;
	for (const auto* name: OptionalHud) {
		lua_pushstring(L, name);
		lua_rawseti(L, hud, ++index);
	}
	lua_createtable(L, 0, 3);
	const int module = lua_gettop(L);
	const auto member = [&](const char* name, const lua_CFunction action) {
		lua_pushvalue(L, loader);
		lua_pushvalue(L, environment);
		lua_pushvalue(L, module);
		lua_pushvalue(L, hud);
		lua_pushcclosure(L, action, 4);
		lua_setfield(L, module, name);
	};
	member("Defaults", Defaults);
	member("Value", Value);
	member("Lines", Lines);
	return 1;
}

bool IsOptionPath(std::string_view path)
{
	if (path == "modoptions.lua")
		return true;
	if (!path.starts_with(FragmentFolder))
		return false;
	const auto leaf = path.substr(std::string_view(FragmentFolder).size());
	return leaf.ends_with(".lua") && leaf.find('/') == leaf.npos;
}

void PushIncludedValue(lua_State* L, const Json::Value& value) {
	switch (value.type()) {
		case Json::arrayValue:
			lua_createtable(L, static_cast<int>(value.size()), 0);
			for (Json::ArrayIndex i = 0; i < value.size(); ++i) {
				PushIncludedValue(L, value[i]);
				lua_rawseti(L, -2, static_cast<int>(i) + 1);
			}
			break;
		case Json::objectValue:
			lua_createtable(L, 0, static_cast<int>(value.size()));
			for (const auto& key: value.getMemberNames()) {
				lua_pushlstring(L, key.data(), key.size());
				PushIncludedValue(L, value[key]);
				lua_rawset(L, -3);
			}
			break;
		case Json::stringValue: {
			const auto text = value.asString();
			lua_pushlstring(L, text.data(), text.size());
			break;
		}
		case Json::booleanValue: lua_pushboolean(L, value.asBool()); break;
		case Json::nullValue: lua_pushnil(L); break;
		default: lua_pushnumber(L, value.asDouble()); break;
	}
}

void PushTypedChunk(lua_State* L, const std::vector<std::uint8_t>& bytes, const std::string& source, bool root)
{
	Json::CharReaderBuilder strict;
	Json::CharReaderBuilder::strictMode(&strict.settings_);
	strict["allowTrailingCommas"] = false;
	// Same bounded grammar as Unitsync: wrapper, array, option object and list items.
	constexpr int stackLimit = 7;
	strict["stackLimit"] = stackLimit;
	const std::unique_ptr<Json::CharReader> reader(strict.newCharReader());
	const char* data = reinterpret_cast<const char*>(bytes.data());
	Json::Value document;
	std::string errors;
	if (!reader->parse(data, data + bytes.size(), &document, &errors) ||
			!document.isObject() || !document["options"].isArray())
		throw content_error("Invalid game options in " + source + ": " + errors);
	if (!lua_checkstack(L, 2 * stackLimit))
		throw content_error("Insufficient Lua stack for " + source);
	PushIncludedValue(L, document["options"]);
	lua_pushcclosure(L, root ? CanonicalRows : FragmentRows, 1);
}

} // namespace

bool InOptionRead(lua_State* L)
{
	// Recheck the mount: LuaUI's VFS.UseArchive temporarily replaces the game
	// in this same state. Nested option loads restore the previous scope.
	for (const auto* scope = optionRead; scope != nullptr; scope = scope->previous) {
		if (scope->vm == lua_topointer(L, LUA_REGISTRYINDEX))
			return HasDataOnlyGame();
	}
	return false;
}

IncludeResult PrepareInclude(lua_State* L, const std::string& path, const std::string& modes, std::string& code)
{
	const auto normalized = FileSystem::GetNormalizedPath(StringToLower(path));
	if (!IsOptionPath(normalized))
		return IncludeResult::Ordinary;
	try {
		for (char mode: modes) {
			const std::string one(1, mode);
			if (CVFSHandler::GetModeSection(mode) == CVFSHandler::Error) {
				// RAW and PWD use the path exactly as supplied. LuaVFS has already
				// applied this binding's permission filter and caller's mode order.
				CFileHandler file(path, one);
				if (file.FileExists() && file.LoadStringData(code))
					return IncludeResult::Source;
				continue;
			}
			std::vector<std::uint8_t> bytes;
			std::string source;
			using Fragment = CVFSHandler::OptionFragment;
			switch (vfsHandler->LoadOptionFragment(path, one, MaxCatalogBytes, bytes, source)) {
				case Fragment::OtherPath: return IncludeResult::Ordinary;
				case Fragment::Missing: continue;
				case Fragment::Lua:
					code.assign(bytes.begin(), bytes.end());
					return IncludeResult::Source;
				case Fragment::Json:
					PushTypedChunk(L, bytes, source, normalized == "modoptions.lua");
					return IncludeResult::Function;
			}
		}
		return IncludeResult::Missing;
	} catch (const std::exception& e) {
		lua_pushstring(L, e.what());
	}
	return IncludeResult::Error;
}

bool FileExists(const std::string& path, const std::string& modes)
{
	const auto normalized = FileSystem::GetNormalizedPath(StringToLower(path));
	if (!IsOptionPath(normalized))
		return CFileHandler::FileExists(path, modes);
	const auto names = vfsHandler->GetOptionFragmentNames(modes, true);
	return std::binary_search(names.begin(), names.end(), normalized) ||
		CFileHandler::FileExists(path, CFileHandler::AllowModes(modes, SPRING_VFS_RAW SPRING_VFS_PWD));
}

void CompleteDirList(const std::string& dir, const std::string& pattern, const std::string& modes,
		bool recursive, std::vector<std::string>& files)
{
	auto normalized = FileSystem::GetNormalizedPath(StringToLower(dir));
	if (!normalized.empty() && normalized.back() != '/')
		normalized += '/';
	if (!std::string_view(FragmentFolder).starts_with(normalized))
		return;
	const auto names = vfsHandler->GetOptionFragmentNames(modes, true);
	const auto loose = CFileHandler::AllowModes(modes, SPRING_VFS_RAW SPRING_VFS_PWD);
	std::erase_if(files, [&](const auto& file) {
		const auto path = FileSystem::GetNormalizedPath(StringToLower(file));
		return IsOptionPath(path) && !std::binary_search(names.begin(), names.end(), path) &&
			!CFileHandler::FileExists(file, loose);
	});
	std::string prefix = dir;
	if (!prefix.empty() && prefix.back() != '/' && prefix.back() != '\\')
		prefix += '/';
	const spring::regex glob {FileSystem::ConvertGlobToRegex(pattern.empty() ? "*" : pattern), spring::regex::icase};
	for (const auto& path: names) {
		if (!path.starts_with(normalized))
			continue;
		const auto relative = path.substr(normalized.size());
		if ((recursive || relative.find('/') == relative.npos) && spring::regex_match(relative, glob))
			files.push_back(prefix + relative);
	}
	std::sort(files.begin(), files.end());
	files.erase(std::unique(files.begin(), files.end()), files.end());
}

std::map<std::string, std::string> CatalogDefaults()
{
	std::map<std::string, std::string> defaults;
	if (gameSetup == nullptr || !ReadDefaults(defaults))
		defaults.clear();
	return defaults;
}

void PushLua(lua_State* L)
{
	lua_pushliteral(L, "LobbySwitches");
	lua_newtable(L);
	lua_pushliteral(L, "New");
	lua_newtable(L);
	const int stock = lua_gettop(L);
	const auto save = [&](const char* table, const char* field) {
		PushBinding(L, LUA_GLOBALSINDEX, table, field);
		lua_setfield(L, stock, field);
	};
	for (const auto& binding: RootBindings)
		save(binding.table, binding.field);
	for (const auto& binding: HelperBindings)
		save(binding.table, binding.field);
	save("string", "find");
	lua_pushcclosure(L, New, 1);
	lua_rawset(L, -3);
	lua_rawset(L, -3);
}

} // namespace KT1::LobbySwitches
