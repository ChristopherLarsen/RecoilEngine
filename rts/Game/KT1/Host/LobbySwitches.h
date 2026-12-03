/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HOST_LOBBY_SWITCHES_H
#define KT1_HOST_LOBBY_SWITCHES_H

#include <map>
#include <string>
#include <vector>

struct lua_State;

namespace KT1::LobbySwitches {
void PushLua(lua_State* L);
// The packaged catalog's switches at their defaults, "0" or "1"; empty without a valid catalog.
std::map<std::string, std::string> CatalogDefaults();

// These hooks are active only during the protected option read in this Lua VM.
bool InOptionRead(lua_State* L);
enum class IncludeResult { Ordinary, Missing, Source, Function, Error };
IncludeResult PrepareInclude(lua_State* L, const std::string& path, const std::string& modes, std::string& code);
bool FileExists(const std::string& path, const std::string& modes);
void CompleteDirList(const std::string& dir, const std::string& pattern, const std::string& modes,
		bool recursive, std::vector<std::string>& files);
}

#endif
