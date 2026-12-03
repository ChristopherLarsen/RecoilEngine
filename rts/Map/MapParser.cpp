/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "MapParser.h"

#include "Lua/LuaParser.h"
#if !defined UNITSYNC && !defined DEDICATED && !defined BUILDING_AI
#include "Lua/LuaSyncedRead.h"
#include "Game/GameSetup.h"
#endif
#include "System/float3.h"
#include "System/StringUtil.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/MapInfoData.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/Log/ILog.h"

#include <cassert>
#include <cctype>

#include "System/Misc/TracyDefs.h"

static const char* mapInfos[] = {"maphelper/mapinfo.lua", "mapinfo.lua"};
static const char* vfsModes   = SPRING_VFS_MAP_BASE;


std::string MapParser::GetMapConfigName(const std::string& mapFileName)
{
	const std::string directory = FileSystem::GetDirectory(mapFileName);
	const std::string filename  = FileSystem::GetBasename(mapFileName);
	const std::string extension = FileSystem::GetExtensionLowerCase(mapFileName);

	if (extension == "smf")
		return directory + filename + ".smd";

	return mapFileName;
}


// check if map supplies its own info, otherwise rely on basecontent
MapParser::MapParser(const std::string& mapFileName): parser(mapInfos[CFileHandler::FileExists(mapInfos[1], vfsModes)], vfsModes, vfsModes)
{
	RECOIL_DETAILED_TRACY_ZONE;
	std::vector<std::uint8_t> data;
	bool ownsMap = false;
	const int native = vfsHandler == nullptr ? -1 : vfsHandler->LoadNativeMapInfo(mapFileName, data, ownsMap);
	if (native >= 0) {
		bool terrainFixture = false;
#if !defined UNITSYNC && !defined DEDICATED && !defined BUILDING_AI
		const auto& options = CGameSetup::GetMapOptions();
		const auto terrain = options.find("fixture_terrain");
		terrainFixture = terrain != options.end() && terrain->second == "1";
#endif
		const auto text = native == 0 || data.empty() ? std::string_view{} :
			std::string_view(reinterpret_cast<const char*>(data.data()), data.size());
		// Multiple mounted maps can select a different root metadata provider in the legacy VFS.
		if (KT1::MapInfoData::Load(parser, text, terrainFixture, ownsMap ? mapFileName : std::string{})) {
			LOG("[KT1 mapinfo] native load %s (terrain option=%d)", mapFileName.c_str(), terrainFixture);
			return;
		}
		errorLog = parser.GetErrorLog();
		return;
	}

	parser.GetTable("Map");
	parser.AddString("fileName", FileSystem::GetFilename(mapFileName));
	parser.AddString("fullName", mapFileName);
	parser.AddString("configFile", GetMapConfigName(mapFileName));
	parser.EndTable();

#if !defined UNITSYNC && !defined DEDICATED && !defined BUILDING_AI
	// this should not be included with unitsync:
	// 1. avoids linkage with LuaSyncedRead
	// 2. MapOptions are not valid during unitsync map parsing
	parser.GetTable("Spring");
	parser.AddFunc("GetMapOptions", LuaSyncedRead::GetMapOptions);
	parser.EndTable();
#endif

	if (parser.Execute())
		return;

	errorLog = parser.GetErrorLog();
}


bool MapParser::GetStartPos(int team, float3& pos)
{
	RECOIL_DETAILED_TRACY_ZONE;
	errorLog.clear();

	if (!parser.IsValid()) {
		errorLog = "[MapParser] can not get start-position for team " + IntToString(team) + ": " + parser.GetErrorLog();
		return false;
	}

	const LuaTable&  rootTable = parser.GetRoot();
	const LuaTable& teamsTable =  rootTable.SubTable("teams");
	const LuaTable&  teamTable = teamsTable.SubTable(team);
	const LuaTable&   posTable =  teamTable.SubTable("startPos");

	if (!posTable.IsValid()) {
		errorLog = "[MapParser] start-position for team " + IntToString(team) + " not defined in the map's config";
		return false;
	}

	pos.x = posTable.GetFloat("x", pos.x);
	pos.z = posTable.GetFloat("z", pos.z);
	return true;
}
