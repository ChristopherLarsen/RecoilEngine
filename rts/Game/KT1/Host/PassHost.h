/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: runs the rules' passes (Core/Registry/LuaLayers.h) in a game whose package has no Lua rules. A pass keeps the order the
// gadget handler gave it: ascending layer, then name, for every call-in; an Allow call-in ends at the first no. A package with
// LuaRules/kt1_passes.lua runs them from its Lua handler: this host then stays off.
//
// Required systems: data/kt1/required.json { "systems": ["Orders", ...] } names what the package cannot be played without. A match
// in an engine that has one of them not on ends at its first step with an error in the log.

#ifndef KT1_HOST_PASS_HOST_H
#define KT1_HOST_PASS_HOST_H

#include <string>

namespace KT1::PassHost {

void Start();      // at game setup, before any Lua loads
void Begin();      // where LuaRules loads (on a load of a saved game too): the passes' Initialize
bool Message(const std::string& msg, int player);   // a player's message to LuaRules; true: a pass took it
void Reset();      // game shutdown

// LuaRules' files: main.lua and draw.lua, or with none in the package a development build's dev_main.lua and dev_draw.lua; with
// neither the game runs without LuaRules
const char* SyncedFile();
const char* UnsyncedFile();

} // namespace KT1::PassHost

#endif
