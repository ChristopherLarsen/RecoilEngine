/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data, T07: the LuaParser hooks for baked def files (the form is in DefsBake.h).

#ifndef KT1_DATA_DEFS_BAKE_ENGINE_H
#define KT1_DATA_DEFS_BAKE_ENGINE_H

#include <string>

struct lua_State;

namespace KT1::Data {

// Pushes the baked root table for `parserFile` when `indexFile` names one that matches the mod options. 1: pushed
// (usedFile names it); 0: nothing pushed, run the Lua; -1: a broken index or baked file, `error` says why.
int LoadBakedRoot(lua_State* L, const std::string& indexFile, const std::string& parserFile, const std::string& modes,
                  std::string& usedFile, std::string& error);

// Dev only: with env KT1_DEFS_DUMP=<dir>, writes the table at `index` in the bake form to <dir>/<parserFile>.json
// ('/' becomes '_'). Logs and returns on any failure; never changes the table.
void DumpIfAsked(lua_State* L, int index, const std::string& parserFile);

} // namespace KT1::Data

#endif
