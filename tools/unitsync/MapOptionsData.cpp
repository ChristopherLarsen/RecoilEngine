/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Static lobby options (T08). Use the ordinary Option parser for all common and typed fields.

#include "MapOptionsData.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>
#include <utility>
#include <json/json.h>

#include "Lua/LuaParser.h"
#include "Lua/LuaIO.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaUtils.h"
#include "System/Exceptions.h"
#include "System/FileSystem/ArchiveLoader.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/FileSystem/Archives/IArchive.h"
#include "System/Log/ILog.h"
#include "System/SpringRegex.h"
#include "System/StringUtil.h"

namespace {

constexpr const char* MAP_PATH = "mapconfig/map_options.json";
constexpr const char* MOD_PATH = "kt1_mod_options.json";
constexpr const char* MOD_DATA_BASE = "kt1_mod_options.base.json";
constexpr const char* MOD_FRAGMENTS = "gamedata/kt1/options/";
constexpr int MAX_BYTES = 1024 * 1024; // DESIGN: limit for an archive's static option document
constexpr const char* OPTIONS = "PackagedOptionsData";
constexpr int MAX_DEPTH = 4; // DESIGN: document, option row, items, item row, scalar

template<class Key>
void PushValue(LuaParser& parser, const Key& key, const Json::Value& value, int depth = 0) {
	if (depth > MAX_DEPTH)
		throw content_error("Map options data is nested past a list-item field");
	switch (value.type()) {
		case Json::arrayValue:
			parser.GetTable(key, true);
			for (Json::ArrayIndex i = 0; i < value.size(); ++i)
				PushValue(parser, static_cast<int>(i) + 1, value[i], depth + 1);
			parser.EndTable();
			break;
		case Json::objectValue:
			parser.GetTable(key, true);
			for (const std::string& name : value.getMemberNames())
				PushValue(parser, name, value[name], depth + 1);
			parser.EndTable();
			break;
		case Json::booleanValue:
			parser.AddBool(key, value.asBool());
			break;
		case Json::stringValue:
			parser.AddString(key, value.asString());
			break;
		case Json::intValue:
		case Json::uintValue:
		case Json::realValue: {
			const float number = value.asFloat();
			if (!std::isfinite(number))
				throw content_error("Map options data contains a non-finite number");
			parser.AddFloat(key, number);
			break;
		}
		default:
			throw content_error("Map options data does not support null values");
	}
}

void ParseOptionDocument(const std::vector<std::uint8_t>& bytes, const std::string& source,
		const char* label, Json::Value& root, bool fragment = false) {
	Json::CharReaderBuilder builder;
	Json::CharReaderBuilder::strictMode(&builder.settings_);
	builder["allowTrailingCommas"] = false;
	// One additional object encloses the ordered options array in a fragment.
	builder["stackLimit"] = MAX_DEPTH + 2 + int(fragment);
	const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	std::string errors;
	const char* data = reinterpret_cast<const char*>(bytes.data());
	const bool valid = reader->parse(data, data + bytes.size(), &root, &errors);
	if (fragment) {
		if (!valid || !root.isObject() || !root["options"].isArray())
			throw content_error("Expected a JSON object with an options array in " + source + ": " + errors);
	} else if (!valid || !root.isArray()) {
		throw content_error(std::string("Expected a JSON array of ") + label + " options in " + source + ": " + errors);
	}
}

bool ReadArchiveOptions(const std::string& archiveName, const char* path, const char* label,
		Json::Value& root, std::string& source, const char* requiredMember = nullptr) {
	const std::string archivePath = archiveScanner->GetArchivePath(archiveName);
	if (archivePath.empty())
		return false;

	// Read the chosen physical archive directly, outside VFS and dependency lookup.
	const std::unique_ptr<IArchive> archive(archiveLoader.OpenArchive(archivePath + archiveName));
	if (!archive)
		throw content_error(std::string("Could not open the selected ") + label + " archive: " + archiveName);
	if (requiredMember != nullptr && archive->FindFile(requiredMember) == archive->NumFiles())
		return false;
	const unsigned file = archive->FindFile(path);
	if (file == archive->NumFiles())
		return false;

	source = archiveName + ":" + path;
	const int size = archive->FileSize(file);
	std::vector<std::uint8_t> bytes;
	if (size <= 0 || size > MAX_BYTES || !archive->GetFile(file, bytes) || bytes.size() != static_cast<size_t>(size))
		throw content_error(std::string("Could not read ") + label + " options data: " + source);

	ParseOptionDocument(bytes, source, label, root);
	return true;
}

std::string MountedPrimaryGame() {
	std::string primary;
	for (const auto& name : vfsHandler->GetAllArchiveNames()) {
		if (archiveScanner->GetArchiveData(name).GetModType() != modtype::primary)
			continue;
		if (!primary.empty() && primary != name)
			return {};
		primary = name;
	}
	return primary;
}

bool HasLegacyOverride(const std::string& primary, const char* modes) {
	const auto legacyOwner = CFileHandler::GetArchiveContainingFile("ModOptions.lua", modes);
	if (!legacyOwner.empty() && legacyOwner != primary)
		return true;

	for (const auto& path : CFileHandler::DirList(MOD_FRAGMENTS, "*.lua", modes, false)) {
		if (CFileHandler::GetArchiveContainingFile(path, modes) != primary)
			return true;
	}
	return false;
}

struct MixedRoot {
	const char* modes;
	std::vector<std::pair<int, Option>> typedRows;
	std::vector<Option> base;
};

bool HasDataOnlyOptionLayout(const std::string& primary) {
	return !primary.empty()
		&& vfsHandler->FileExistsInArchive(MOD_PATH, primary, CVFSHandler::Mod)
		&& vfsHandler->FileExistsInArchive(MOD_DATA_BASE, primary, CVFSHandler::Mod)
		&& !vfsHandler->FileExistsInArchive("modoptions.lua", primary, CVFSHandler::Mod);
}

bool IsOptionInclude(const std::string& normalized) {
	const std::string_view path(normalized);
	if (!path.starts_with(MOD_FRAGMENTS))
		return false;
	const auto name = path.substr(std::string_view(MOD_FRAGMENTS).size());
	return name.ends_with(".lua") && name.find('/') == name.npos;
}

// A physical mod's Include gets a fresh table with the authored keys and values,
// before option getters apply their defaults. No first-party Lua chunk is executed.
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

LuaParser::IncludedFile IncludeOptionFile(lua_State* L, const std::string& path, const std::string& modes, std::string& code) {
	using Result = LuaParser::IncludedFile;
	if (!IsOptionInclude(FileSystem::GetNormalizedPath(StringToLower(path))))
		return Result::Ordinary;
	try {
		std::vector<std::uint8_t> bytes;
		std::string source;
		using Fragment = CVFSHandler::OptionFragment;
		switch (vfsHandler->LoadOptionFragment(path, modes, MAX_BYTES, bytes, source)) {
			case Fragment::OtherPath: return Result::Ordinary;
			case Fragment::Missing: return Result::Missing;
			case Fragment::Lua:
				code.assign(bytes.begin(), bytes.end());
				return Result::Contents;
			case Fragment::Json: {
				Json::Value fragment;
				ParseOptionDocument(bytes, source, "game", fragment, true);
				// JSON nesting is bounded by ParseOptionDocument. Object keys and
				// child values each need a stack slot at every level.
				if (!lua_checkstack(L, 2 * (MAX_DEPTH + 3)))
					throw content_error("Insufficient Lua stack to include " + source);
				PushIncludedValue(L, fragment["options"]);
				return Result::Value;
			}
		}
	} catch (const std::exception& e) {
		lua_pushstring(L, e.what());
	}
	return Result::Error;
}

std::optional<bool> OptionFileExists(const std::string& path, const std::string& modes) {
	const auto normalized = FileSystem::GetNormalizedPath(StringToLower(path));
	if (!IsOptionInclude(normalized))
		return std::nullopt;
	const auto names = vfsHandler->GetOptionFragmentNames(modes);
	return std::binary_search(names.begin(), names.end(), normalized);
}

void ListOptionFiles(const std::string& dir, const std::string& pattern, const std::string& modes,
		bool recursive, std::vector<std::string>& files) {
	std::string normalized = FileSystem::GetNormalizedPath(StringToLower(dir));
	if (!normalized.empty() && normalized.back() != '/')
		normalized += '/';
	if (!std::string_view(MOD_FRAGMENTS).starts_with(normalized) || (!recursive && normalized != MOD_FRAGMENTS))
		return;

	const auto names = vfsHandler->GetOptionFragmentNames(modes);
	// Physical lower-priority entries can outlive a removed virtual winner.
	std::erase_if(files, [&](const std::string& file) {
		const auto path = FileSystem::GetNormalizedPath(StringToLower(file));
		return IsOptionInclude(path) && !std::binary_search(names.begin(), names.end(), path);
	});
	std::string prefix = dir;
	if (!prefix.empty() && prefix.back() != '/' && prefix.back() != '\\')
		prefix += '/';
	const spring::regex glob{FileSystem::ConvertGlobToRegex(pattern.empty() ? "*" : pattern), spring::regex::icase};
	for (const auto& name: names) {
		const auto relative = name.substr(normalized.size());
		if (spring::regex_match(relative, glob))
			files.push_back(prefix + relative);
	}
	std::sort(files.begin(), files.end());
	files.erase(std::unique(files.begin(), files.end()), files.end());
}

void ConfigureOptionParser(LuaParser& parser) {
	static const LuaParser::FileView view{IncludeOptionFile, OptionFileExists, ListOptionFiles};
	parser.SetFileView(view);
}

// Called under the native root function. VFS.Include applies the caller's current
// environment (including an __fenv proxy) at each include, after loading the chunk.
int RunForeignFragment(lua_State* L) {
	size_t size;
	const char* code = luaL_checklstring(L, 1, &size);
	const char* path = luaL_checkstring(L, 2);
	if (luaL_loadbuffer(L, code, size, path) != 0)
		return lua_error(L);
	LuaUtils::PushCurrentFuncEnv(L, "Include");
	if (!lua_setfenv(L, -2))
		return luaL_error(L, "Include(): error with setfenv");
	lua_call(L, 0, 1);
	return 1;
}

void AppendTyped(lua_State* L, MixedRoot& root, int& index, std::vector<Option>& rows) {
	for (auto& option: rows) {
		root.typedRows.emplace_back(++index, std::move(option));
		// This slot stays occupied for the final ordered row reader. Its actual
		// option never round-trips through Spring's single-precision lua_Number.
		lua_pushboolean(L, false);
		lua_rawseti(L, 1, index);
	}
}

int CheckFragmentEnvironment(lua_State* L) {
	LuaUtils::PushCurrentFuncEnv(L, "Include");
	return 0;
}

int BuildMixedRoot(lua_State* L) {
	auto& root = *static_cast<MixedRoot*>(lua_touserdata(L, lua_upvalueindex(1)));
	try {
		lua_newtable(L);
		bool ranForeignChunk = false;
		int index = 0;
		AppendTyped(L, root, index, root.base);
		// The bundled Lua 5.1 l_strcmp compares filename bytes with strncmp.
		const spring::regex glob {FileSystem::ConvertGlobToRegex("*.lua"), spring::regex::icase};
		for (const auto& path: vfsHandler->GetOptionFragmentNames(root.modes)) {
			if (!spring::regex_match(FileSystem::GetFilename(path), glob))
				continue;
			if (!LuaIO::IsSimplePath(path))
				throw content_error("Include(): bad pathname " + path);
			std::vector<std::uint8_t> bytes;
			std::string source;
			using Fragment = CVFSHandler::OptionFragment;
			const auto kind = vfsHandler->LoadOptionFragment(path, root.modes, MAX_BYTES, bytes, source);
			if (kind == Fragment::Json) {
				if (ranForeignChunk) {
					// Earlier add-ons can replace the root environment proxy between includes.
					lua_pushcfunction(L, CheckFragmentEnvironment);
					if (lua_pcall(L, 0, 0, 0) != 0)
						throw content_error(lua_tostring(L, -1));
				}
				Json::Value fragment;
				ParseOptionDocument(bytes, source, "game", fragment, true);
				std::vector<Option> typed;
				option_parseOptionsFromJson(typed, fragment["options"], source);
				AppendTyped(L, root, index, typed);
				continue;
			}
			if (kind != Fragment::Lua)
				throw content_error("Include() file missing '" + path + "'");

			std::string code(bytes.begin(), bytes.end());
			LuaUtils::TracyRemoveAlsoExtras(code.data());
			lua_pushcfunction(L, RunForeignFragment);
			lua_pushlstring(L, code.data(), code.size());
			lua_pushlstring(L, path.data(), path.size());
			if (lua_pcall(L, 2, 1, 0) != 0) {
				const char* error = lua_tostring(L, -1);
				throw content_error("Include() " + path + ": " + (error ? error : "Lua error"));
			}
			ranForeignChunk = true;
			if (lua_toboolean(L, -1)) {
				if (!lua_istable(L, -1))
					throw content_error("Expected an option list from " + path);
				for (int i = 1; ; ++i) {
					lua_rawgeti(L, -1, i);
					if (lua_isnil(L, -1)) {
						lua_pop(L, 1);
						break;
					}
					lua_rawseti(L, 1, ++index);
				}
			}
			lua_pop(L, 1);
		}
		return 1;
	} catch (const std::exception& e) {
		lua_pushstring(L, e.what());
	}
	return lua_error(L);
}

bool ParseMixedOptionRoot(const std::string& primary, const std::string& rootName, const char* modes,
		std::vector<Option>& options, std::set<std::string>* keys) {
	std::vector<std::uint8_t> bytes;
	std::string source;
	const auto kind = vfsHandler->LoadOptionFragment(rootName, modes, MAX_BYTES, bytes, source);
	if (kind == CVFSHandler::OptionFragment::Lua && HasDataOnlyOptionLayout(primary)) {
		LuaParser parser(rootName, modes, modes);
		ConfigureOptionParser(parser);
		parser.SetFileContents(std::string(bytes.begin(), bytes.end()));
		option_parseOptionsFromParser(options, parser, rootName, keys);
		LOG("[KT1 options] physical custom root from %s (%s)", source.c_str(), modes);
		return true;
	}
	if (kind != CVFSHandler::OptionFragment::Json)
		return false;

	Json::Value base;
	ParseOptionDocument(bytes, source, "game", base, true);
	MixedRoot root {modes, {}, {}};
	option_parseOptionsFromJson(root.base, base["options"], source);
	LuaParser parser(rootName, modes, modes);
	ConfigureOptionParser(parser);
	if (!parser.ExecuteRootFunction(BuildMixedRoot, &root))
		throw content_error("luaParser.Execute() failed: " + parser.GetErrorLog());
	option_collectMixedRows(options, parser, rootName, keys, root.typedRows);
	LOG("[KT1 options] mixed canonical root from %s (%s)", primary.c_str(), modes);
	return true;
}

} // namespace

bool ParseMapOptionsData(const std::string& mapName, std::vector<Option>& options, std::set<std::string>& keys) {
	Json::Value root;
	std::string source;
	if (!ReadArchiveOptions(archiveScanner->ArchiveFromName(mapName), MAP_PATH, "map", root, source))
		return false;

	// Preserve the established map table reader and its conversion rules.
	LuaParser parser(std::string("return ") + OPTIONS, SPRING_VFS_NONE);
	PushValue(parser, std::string(OPTIONS), root);
	std::vector<Option> parsed;
	auto parsedKeys = keys;
	option_parseOptionsFromParser(parsed, parser, source, &parsedKeys, true);
	options = std::move(parsed);
	keys = std::move(parsedKeys);
	return true;
}

bool ParseModOptionsData(std::vector<Option>& options, std::set<std::string>& keys) {
	const auto primary = MountedPrimaryGame();
	if (primary.empty())
		return false;
	if (HasLegacyOverride(primary, SPRING_VFS_MOD))
		return ParseMixedOptionRoot(primary, "ModOptions.lua", SPRING_VFS_MOD, options, &keys);

	// Validate all game rows together, then retain the ordinary EngineOptions priority.
	const auto archiveName = archiveScanner->ArchiveFromName(primary);
	Json::Value root;
	std::string source;
	if (!ReadArchiveOptions(archiveName, MOD_PATH, "game", root, source))
		return false;

	std::vector<Option> gameOptions;
	option_parseOptionsFromJson(gameOptions, root, source);

	auto result = options;
	auto resultKeys = keys;
	for (auto& option : gameOptions) {
		if (resultKeys.insert(option.key).second) {
			result.push_back(std::move(option));
		} else {
			LOG_L(L_WARNING, "Game option %s from %s is already declared by EngineOptions",
					option.key.c_str(), archiveName.c_str());
		}
	}
	LOG("[KT1 options] native mod options from %s (%u options)", primary.c_str(),
			static_cast<unsigned>(result.size() - options.size()));
	options = std::move(result);
	keys = std::move(resultKeys);
	return true;
}

bool ParseCustomModOptionsData(const std::string& fileName, std::vector<Option>& options) {
	const std::string lowerName = StringToLower(fileName);
	if (FileSystem::GetNormalizedPath(lowerName) != "modoptions.lua") {
		std::vector<std::uint8_t> bytes;
		std::string source;
		using Fragment = CVFSHandler::OptionFragment;
		switch (vfsHandler->LoadOptionFragment(fileName, SPRING_VFS_ZIP, MAX_BYTES, bytes, source)) {
			case Fragment::OtherPath: return false;
			case Fragment::Missing:
				throw content_error("luaParser.Execute() failed: could not open file: " + fileName);
			case Fragment::Lua: {
				LuaParser parser(fileName, SPRING_VFS_ZIP, SPRING_VFS_ZIP);
				if (HasDataOnlyOptionLayout(MountedPrimaryGame()))
					ConfigureOptionParser(parser);
				parser.SetFileContents(std::string(bytes.begin(), bytes.end()));
				option_parseOptionsFromParser(options, parser, fileName, nullptr);
				return true;
			}
			case Fragment::Json: {
				Json::Value fragment;
				ParseOptionDocument(bytes, source, "game", fragment, true);
				std::vector<Option> parsed;
				option_parseOptionsFromJson(parsed, fragment["options"], source);
				LOG("[KT1 options] native custom fragment from %s (%u options)", source.c_str(),
					static_cast<unsigned>(parsed.size()));
				options = std::move(parsed);
				return true;
			}
		}
		return false;
	}

	// A physical legacy root keeps its original handling of lexical aliases.
	const auto primary = MountedPrimaryGame();
	if (primary.empty() || (lowerName != "modoptions.lua" && !HasDataOnlyOptionLayout(primary)))
		return false;
	if (HasLegacyOverride(primary, SPRING_VFS_ZIP))
		return ParseMixedOptionRoot(primary, fileName, SPRING_VFS_ZIP, options, nullptr);

	Json::Value root;
	std::string source;
	const auto archiveName = archiveScanner->ArchiveFromName(primary);
	// The selected archive must opt in through its own per-system data layout.
	if (!ReadArchiveOptions(archiveName, MOD_PATH, "game", root, source, MOD_DATA_BASE))
		return false;

	std::vector<Option> parsed;
	option_parseOptionsFromJson(parsed, root, source);
	LOG("[KT1 options] native custom mod options from %s (%u options)", primary.c_str(),
			static_cast<unsigned>(parsed.size()));
	options = std::move(parsed);
	return true;
}
