/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef _OPTION_CPP
#define _OPTION_CPP

#include "System/Option.h"

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

#include "System/StringUtil.h"
#include "System/Exceptions.h"
#include "System/Log/ILog.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "Lua/LuaParser.h"
#include "Map/MapParser.h"

#include <cassert>
#include <string_view>

static const char* Option_badKeyChars = " =;\r\n\t";

std::string option_getDefString(const Option& option) {

	std::string def;

	switch (option.typeCode) {
		case opt_bool:
			def = option.boolDef ? "true" : "false";
			break;
		case opt_list:
			def = option.listDef;
			break;
		case opt_number: {
			static const size_t fltString_sizeMax = 32;
			char fltString[fltString_sizeMax];
			SNPRINTF(fltString, fltString_sizeMax, "%f", option.numberDef);
			def += fltString;
			break;
		}
		case opt_string:
			def = option.stringDef;
			break;
		case opt_error:
		case opt_section:
		default:
			break;
	}

	return def;
}

template<typename Table>
static void option_parseOption(const Table& root, int index, Option& opt,
		std::set<string>& optionsSet) {

	const auto optTbl = root.SubTable(index);
	if (!optTbl.IsValid()) {
		throw content_error("parseOption: subtable " + IntToString(index) + " is invalid");
	}

	// common options properties
	opt.key = optTbl.GetString("key", "");
	if (opt.key.empty()
			|| (opt.key.find_first_of(Option_badKeyChars) != string::npos)) {
		throw content_error("parseOption: (key=\"" + opt.key + "\") empty key or key contains bad characters (\"" + Option_badKeyChars + "\")");
	}
	opt.key = StringToLower(opt.key);

	opt.scope = optTbl.GetString("scope", "scope");
	if (opt.scope.find_first_of(Option_badKeyChars) != string::npos) {
		throw content_error("parseOption: (key=" + opt.key + ") scope contains bad characters (\"" + Option_badKeyChars + "\"): \"" + opt.scope + "\"");
	}
	opt.scope = StringToLower(opt.scope);

	if (optionsSet.find(opt.key) != optionsSet.end()) {
		throw content_error("parseOption: key \"" + opt.key + "\" exists already");
	}
	opt.name = optTbl.GetString("name", opt.key);
	if (opt.name.empty()) {
		throw content_error("parseOption: (key=" + opt.key + ") empty name");
	}
	opt.desc = optTbl.GetString("desc", opt.name);

	opt.section = optTbl.GetString("section", "");
	opt.style = optTbl.GetString("style", "");

	opt.type = optTbl.GetString("type", "");
	opt.type = StringToLower(opt.type);

	// option type specific properties
	if (opt.type == "bool") {
		opt.typeCode = opt_bool;
		opt.boolDef = optTbl.GetBool("def", false);
	}
	else if (opt.type == "number") {
		opt.typeCode = opt_number;
		opt.numberDef  = optTbl.GetFloat("def",  0.0f);
		opt.numberMin  = optTbl.GetFloat("min",  -1.0e30f);
		opt.numberMax  = optTbl.GetFloat("max",  +1.0e30f);
		opt.numberStep = optTbl.GetFloat("step", 0.0f);
	}
	else if (opt.type == "string") {
		opt.typeCode = opt_string;
		opt.stringDef    = optTbl.GetString("def", "");
		opt.stringMaxLen = optTbl.GetInt("maxlen", 0);
	}
	else if (opt.type == "list") {
		opt.typeCode = opt_list;

		const auto listTbl = optTbl.SubTable("items");
		if (!listTbl.IsValid()) {
			throw content_error("parseOption: (key=" + opt.key + ") subtables: items invalid");
		}

		for (int i = 1; listTbl.KeyExists(i); i++) {
			OptionListItem item;

			// string format
			item.key = listTbl.GetString(i, "");
			if (!item.key.empty() &&
			    (item.key.find_first_of(Option_badKeyChars) == string::npos)) {
				item.name = item.key;
				item.desc = item.name;
				opt.list.push_back(item);
				continue;
			}

			// table format  (name & desc)
			const auto itemTbl = listTbl.SubTable(i);
			if (!itemTbl.IsValid()) {
				throw content_error("parseOption: (key=" + opt.key + ") subtables: subtable " + IntToString(i) + " contains invalid items");
			}
			item.key = itemTbl.GetString("key", "");
			if (item.key.empty() || (item.key.find_first_of(Option_badKeyChars) != string::npos)) {
				throw content_error("parseOption: (key=" + opt.key + ") subtables: (key=\"" + item.key + "\") empty key or key contains bad characters (\"" + Option_badKeyChars + "\")");
			}
			item.key = StringToLower(item.key);
			item.name = itemTbl.GetString("name", item.key);
			if (item.name.empty()) {
				throw content_error("parseOption: (key=" + opt.key + ") subtables: (key=" + item.key + ") empty name");
			}
			item.desc = itemTbl.GetString("desc", item.name);
			opt.list.push_back(item);
		}

		if (opt.list.empty()) {
			throw content_error("parseOption: (key=" + opt.key + ") subtables: empty list");
		}

		opt.listDef = optTbl.GetString("def", opt.list[0].name);
	}
	else if (opt.type == "section") {
		opt.typeCode = opt_section;
	}
	else {
		throw content_error("parseOption: (key=" + opt.key + ") unknown type \"" + opt.type + "\"");
	}

	optionsSet.insert(opt.key);
}


namespace {

using KT1::Data::Node;

// Match the option parser's one-based, contiguous table lookups for generated JSON.
class JsonOptionTable {
public:
	explicit JsonOptionTable(const Node* node): node(node) {}

	bool IsValid() const {
		return node != nullptr && (node->kind == Node::Kind::Object || node->kind == Node::Kind::List);
	}

	bool KeyExists(int index) const {
		return At(index) != nullptr;
	}

	JsonOptionTable SubTable(int index) const { return JsonOptionTable(At(index)); }
	JsonOptionTable SubTable(std::string_view key) const { return JsonOptionTable(Find(key)); }

	std::string GetString(int index, const std::string& fallback) const {
		return String(At(index), fallback);
	}

	std::string GetString(std::string_view key, const std::string& fallback) const {
		return String(Find(key), fallback);
	}

	bool GetBool(std::string_view key, bool fallback) const {
		const auto* value = Find(key);
		return value != nullptr && value->kind == Node::Kind::Bool ? value->boolean : fallback;
	}

	float GetFloat(std::string_view key, float fallback) const { return Number(key, fallback); }
	int GetInt(std::string_view key, int fallback) const { return Number(key, fallback); }

private:
	const Node* At(int index) const {
		if (node == nullptr || node->kind != Node::Kind::List ||
				index <= 0 || std::size_t(index) > node->items.size())
			return nullptr;
		return &node->items[index - 1];
	}

	const Node* Find(std::string_view key) const {
		return node != nullptr ? node->Find(key) : nullptr;
	}

	static std::string String(const Node* value, const std::string& fallback) {
		return value != nullptr && value->kind == Node::Kind::String ? value->text : fallback;
	}

	template<typename NumberType>
	NumberType Number(std::string_view key, NumberType fallback) const {
		const auto* value = Find(key);
		if (value == nullptr || value->kind != Node::Kind::Number)
			return fallback;
		NumberType number{};
		if (KT1::Data::ReadNumber(value->text, number) != KT1::Data::NumberError::Ok)
			throw content_error("parseOption: invalid JSON number for " + std::string(key));
		return number;
	}

	const Node* node;
};

bool HasRepeatedOptionKeys(const Node& node) {
	std::set<std::string_view> keys;
	for (const auto& key : node.keys) {
		if (!keys.insert(key).second)
			return true;
	}
	for (const auto& item : node.items) {
		if (HasRepeatedOptionKeys(item))
			return true;
	}
	return false;
}

template<typename Table>
void CollectOptions(const Table& root, std::vector<Option>& options, const std::string& source,
		std::set<std::string>* optionsSet, const std::string& mapName = {}) {
	if (!root.IsValid())
		throw content_error("root table invalid");

	std::set<std::string> local;
	auto& keys = optionsSet != nullptr ? *optionsSet : local;
	for (int index = 1; root.KeyExists(index); ++index) {
		Option opt;
		try {
			option_parseOption(root, index, opt, keys);
			options.push_back(opt);
		} catch (const content_error& err) {
			if (mapName.empty()) {
				LOG_L(L_WARNING, "Failed parsing option %d from %s: %s",
						index, source.c_str(), err.what());
			} else {
				LOG_L(L_WARNING, "Failed parsing map-option %d from %s for map %s: %s",
						index, source.c_str(), mapName.c_str(), err.what());
			}
		}
	}
}

bool ReadPackagedOptions(std::vector<Option>& options, const std::string& source,
		const std::string& legacy, const std::string& vfsMode, std::set<std::string>* optionsSet,
		const std::string& mapName = {}) {
	const auto owner = CFileHandler::GetArchiveContainingFile(source, vfsMode);
	if (owner.empty())
		return false;

	const auto legacyOwner = CFileHandler::GetArchiveContainingFile(legacy, vfsMode);
	if (!legacyOwner.empty() && legacyOwner != owner)
		return false;
	if (!mapName.empty() && owner != archiveScanner->NameFromArchive(archiveScanner->ArchiveFromName(mapName)))
		return false;

	CFileHandler file(source, vfsMode);
	std::string text, error;
	Node root;
	if (!file.LoadStringData(text))
		throw content_error(source + ": could not read the packaged catalog");
	if (!KT1::Data::ReadObject(text, root, error))
		throw content_error(source + ": " + error);
	if (HasRepeatedOptionKeys(root))
		throw content_error(source + ": duplicate JSON key");

	const auto* format = root.Find("format");
	const auto* rows = root.Find("options");
	if (format == nullptr || format->kind != Node::Kind::String || format->text != "kt1-lobby-options-v1" ||
			rows == nullptr || rows->kind != Node::Kind::List)
		throw content_error(source + ": expected a kt1-lobby-options-v1 options list");

	const auto previous = options.size();
	CollectOptions(JsonOptionTable(rows), options, source, optionsSet, mapName);
	LOG("[KT1 options] native %s from %s (%zu options)", source.c_str(), owner.c_str(), options.size() - previous);
	return true;
}

void ParseLuaOptions(std::vector<Option>& options, LuaParser& parser, const std::string& source,
		std::set<std::string>* optionsSet, const std::string& mapName = {}) {
	if (!parser.Execute())
		throw content_error("luaParser.Execute() failed: " + parser.GetErrorLog());
	CollectOptions(parser.GetRoot(), options, source, optionsSet, mapName);
}

} // namespace


void option_parseOptions(
		std::vector<Option>& options,
		const std::string& fileName,
		const std::string& fileModes,
		const std::string& accessModes,
		std::set<std::string>* optionsSet)
{
	if (fileName == "ModOptions.lua" && fileModes == SPRING_VFS_MOD &&
			ReadPackagedOptions(options, "kt1_mod_options.json", fileName, fileModes, optionsSet))
		return;

	LuaParser luaParser(fileName, fileModes, accessModes);
	ParseLuaOptions(options, luaParser, fileName, optionsSet);
}

void option_parseOptionsLuaString(
		std::vector<Option>& options,
		const std::string& optionsLuaString,
		const std::string& accessModes,
		std::set<std::string>* optionsSet)
{
	LuaParser luaParser(optionsLuaString, accessModes);
	ParseLuaOptions(options, luaParser, "<Lua-Text-Chunk>", optionsSet);
}


void option_parseMapOptions(
		std::vector<Option>& options,
		const std::string& fileName,
		const std::string& mapName,
		const std::string& fileModes,
		const std::string& accessModes,
		std::set<std::string>* optionsSet)
{
	const string mapFile    = archiveScanner->MapNameToMapFile(mapName);
	const string configName = MapParser::GetMapConfigName(mapFile);

	if (mapName.empty())
		throw "Missing map name!";

	if (configName.empty())
		throw "Could not determine config-file name from the map name '" + mapName + "'!";

	if (fileName == "MapOptions.lua" && fileModes == SPRING_VFS_MAP &&
			ReadPackagedOptions(options, "kt1_map_options.json", fileName, fileModes, optionsSet, mapName))
		return;

	LuaParser luaParser(fileName, fileModes, accessModes);
	luaParser.GetTable("Map");
	luaParser.AddString("name",     mapName);
	luaParser.AddString("fileName", FileSystem::GetFilename(mapFile));
	luaParser.AddString("fullName", mapFile);
	luaParser.AddString("configFile", configName);
	luaParser.EndTable();

	ParseLuaOptions(options, luaParser, fileName, optionsSet, mapName);
}

#endif // _OPTION_CPP
