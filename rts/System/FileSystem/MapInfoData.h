/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_MAP_INFO_DATA_H
#define KT1_MAP_INFO_DATA_H

#include <string>
#include <string_view>

class LuaParser;
struct lua_State;

namespace KT1::Data { struct Node; }

namespace KT1::MapInfoData {

inline constexpr char ArchiveMember[] = "kt1_mapinfo_v1.json";

// Pushes one value of a data file; an object's "$int" member holds its integer keys.
bool PushData(lua_State* L, const Data::Node& node, std::string& error);

bool Load(LuaParser& parser, std::string_view data, bool terrainFixture, const std::string& expectedMapFile = {});

}

#endif
