/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Static lobby options (T08). Use the ordinary Option parser for all common and typed fields.

#include "MapOptionsData.h"

#include <cmath>
#include <memory>
#include <utility>
#include <json/json.h>

#include "Lua/LuaParser.h"
#include "System/Exceptions.h"
#include "System/FileSystem/ArchiveLoader.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/FileSystem/Archives/IArchive.h"
#include "System/Log/ILog.h"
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
	if (primary.empty() || HasLegacyOverride(primary, SPRING_VFS_MOD))
		return false;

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
	if (StringToLower(fileName) != "modoptions.lua") {
		std::vector<std::uint8_t> bytes;
		std::string source;
		using Fragment = CVFSHandler::OptionFragment;
		switch (vfsHandler->LoadOptionFragment(fileName, MAX_BYTES, bytes, source)) {
			case Fragment::OtherPath: return false;
			case Fragment::Missing:
				throw content_error("luaParser.Execute() failed: could not open file: " + fileName);
			case Fragment::Lua: {
				LuaParser parser(fileName, SPRING_VFS_ZIP, SPRING_VFS_ZIP);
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

	// This query historically gives Lua access to all mounted ZIP sections.
	const auto primary = MountedPrimaryGame();
	if (primary.empty() || HasLegacyOverride(primary, SPRING_VFS_ZIP))
		return false;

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
