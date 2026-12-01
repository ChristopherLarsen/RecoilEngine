/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Static map option definitions (T08). Use the ordinary Option parser for all common and typed fields.

#include "MapOptionsData.h"

#include <cmath>
#include <memory>
#include <utility>
#include <json/json.h>

#include "Lua/LuaParser.h"
#include "System/Exceptions.h"
#include "System/FileSystem/ArchiveLoader.h"
#include "System/FileSystem/ArchiveScanner.h"
#include "System/FileSystem/Archives/IArchive.h"

namespace {

constexpr const char* PATH = "mapconfig/map_options.json";
constexpr int MAX_BYTES = 1024 * 1024; // DESIGN: limit for an archive's static option document
constexpr const char* OPTIONS = "MapOptionsData";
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

} // namespace

bool ParseMapOptionsData(const std::string& mapName, std::vector<Option>& options, std::set<std::string>& keys) {
	const std::string archiveName = archiveScanner->ArchiveFromName(mapName);
	const std::string archivePath = archiveScanner->GetArchivePath(archiveName);
	if (archivePath.empty())
		return false;

	// Open the chosen archive directly. Another map, a raw file or a game dependency cannot supply its options.
	const std::unique_ptr<IArchive> archive(archiveLoader.OpenArchive(archivePath + archiveName));
	if (!archive)
		throw content_error("Could not open the selected map archive: " + archiveName);
	const unsigned file = archive->FindFile(PATH);
	if (file == archive->NumFiles())
		return false;

	const std::string source = archiveName + ":" + PATH;
	const int size = archive->FileSize(file);
	std::vector<std::uint8_t> bytes;
	if (size <= 0 || size > MAX_BYTES || !archive->GetFile(file, bytes) || bytes.size() != static_cast<size_t>(size))
		throw content_error("Could not read map options data: " + source);

	Json::CharReaderBuilder builder;
	Json::CharReaderBuilder::strictMode(&builder.settings_);
	builder["allowTrailingCommas"] = false;
	builder["stackLimit"] = MAX_DEPTH + 2; // DESIGN: includes the reader frame for a scalar
	const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	Json::Value root;
	std::string errors;
	const char* data = reinterpret_cast<const char*>(bytes.data());
	if (!reader->parse(data, data + bytes.size(), &root, &errors) || !root.isArray())
		throw content_error("Expected a JSON array of map options in " + source + ": " + errors);

	// Install typed values, then use the same table reader as the legacy Lua path.
	LuaParser parser(std::string("return ") + OPTIONS, SPRING_VFS_NONE);
	PushValue(parser, std::string(OPTIONS), root);
	std::vector<Option> parsed;
	auto parsedKeys = keys;
	option_parseOptionsFromParser(parsed, parser, source, &parsedKeys, true);
	options = std::move(parsed);
	keys = std::move(parsedKeys);
	return true;
}
