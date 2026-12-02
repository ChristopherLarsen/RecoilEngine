/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_MAP_INFO_DATA_H
#define KT1_MAP_INFO_DATA_H

#include <string>
#include <string_view>

class LuaParser;

namespace KT1::MapInfoData {

inline constexpr char ArchiveMember[] = "kt1_mapinfo_v1.json";

bool Load(LuaParser& parser, std::string_view data, bool terrainFixture, const std::string& expectedMapFile = {});

}

#endif
