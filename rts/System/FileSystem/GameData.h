/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1: a game archive that describes itself in JSON (LUA-FREE, the package). kt1_gameinfo_v1.json takes the place of modinfo.lua:
//   { "format": 1, "game": { "name": ..., "version": ..., "modtype": 1, "depend": [], ... } }
// Such a game also has its engine tables as JSON: data/kt1/modrules.json, sides.json, ai_names.json, each an object whose member of
// the same use ("rules", "sides", "ais") is the table. Their parsers then run no Lua, the base content's included; a missing or
// damaged file is an error. Any other game keeps its Lua files.

#ifndef KT1_GAME_DATA_H
#define KT1_GAME_DATA_H

#include <string_view>

class LuaParser;

namespace KT1::GameData {

inline constexpr char ArchiveMember[] = "kt1_gameinfo_v1.json";

// The archive scanner's read of that file.
bool LoadInfo(LuaParser& parser, std::string_view text);

// True when the game in the VFS describes itself in JSON.
bool Ours();

// In place of parser.Execute(): member `section` of `file` for such a game, the parser's own Lua file for any other.
bool Execute(LuaParser& parser, const char* file, const char* section);

}

#endif
