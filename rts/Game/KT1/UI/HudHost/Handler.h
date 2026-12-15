/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The LuaUI side of the game without Lua files (was LuaUI/main.lua): the engine's stand-in widgets of the HUD and the input layer, and the
// call-ins passed on to them in layer order. A widget that raises an error is logged and removed, the rest keep running. A development
// build's LuaUI/dev_main.lua (never shipped) adds its test widgets: it returns { Load = function(only) -> list, Finish = function() }.
// Globals: WG, LUAUI_DIRNAME, widgetHandler { widgets, RemoveWidget, UpdateCallIns }, the call-ins.

#ifndef KT1_UI_HUD_HANDLER_H
#define KT1_UI_HUD_HANDLER_H

#include <vector>

struct SCommandDescription;
struct lua_State;

namespace KT1::HudHandler {

// Called by the engine when it lays out the selection. A document with no live
// command panels (e.g. a restricted test harness) keeps the engine's own UI.
bool OwnsCommandPanel();
void CommandsChanged();
void PreferEnabled(std::vector<SCommandDescription>& commands);

int LMain(lua_State* L);                // LuaUI's whole start (Lua/LuaUI.cpp, when the game has no LuaUI/main.lua)

} // namespace KT1::HudHandler

#endif
