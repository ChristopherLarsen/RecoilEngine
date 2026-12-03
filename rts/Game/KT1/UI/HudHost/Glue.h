/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a native HUD panel needs from HUD parts that are still Lua, and the WG functions still-Lua widgets call of it (the "lua" and
// "take" doors, Host/HudKit.h): C functions by the door's name, as LuaUI/lib/hud_native_data.lua had them. A name without one here
// is a function of that file. WG and Spring are the running LuaUI's.

#ifndef KT1_UI_HUD_GLUE_H
#define KT1_UI_HUD_GLUE_H

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Host/HudDriver.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Lua/LuaUtils.h"
#include "lib/lua/include/LuaInclude.h"

#include <string>
#include <utility>
#include <vector>

namespace KT1::HudGlue {

using Functions = std::initializer_list<std::pair<const char*, lua_CFunction>>;

enum Place { BRIDGE = 1, WG, SPRING };   // DESIGN: a door function's arguments
void Wg(lua_State* L, const char* path);                       // "hudCursor.Hover": its value on the top, nil when a step is missing
void Spring(lua_State* L, const char* name);                   // Spring's function on the top, as the widgets have it
bool CallWg(lua_State* L, const char* path, int count, int results);   // with the count values on the top; not a function: they are taken, false
void CallSpring(lua_State* L, const char* name, int count, int results);
int Send(lua_State* L, const char* panel, const char* event, int count);   // how many results after the handled flag; -1: off
int NewTable(lua_State* L, Functions list);                    // its place on the stack
void SetWg(lua_State* L, const char* name);                    // WG[name] = the table on the top, taken
void Own(lua_State* L, const char* name);                      // WG[name] or {} on the top, made WG's
bool Run(lua_State* L, const std::string& door);               // HudDriver::DoorFunctions
std::vector<int> Ids(lua_State* L, int table);
void PushIds(lua_State* L, const std::vector<int>& ids);
std::vector<int> Selection(lua_State* L);                      // WG.hud.Selection()
void Push(lua_State* L, const std::string& text);
void Push(lua_State* L, const Data::Node& node);               // as gamedata/gen_data.lua gives it
std::string Text(lua_State* L, int table, const char* field);  // empty: none
void SetText(lua_State* L, const char* field, const std::string& text);   // of the table on the top; empty: nil
void SaveState(lua_State* L, const char* name, lua_CFunction save, lua_CFunction load);   // ui_save_state.lua

// the door functions (GlueSelect.cpp, GlueBuild.cpp, GlueChat.cpp; GlueData.cpp, GlueOptions.cpp)
void Select(lua_State* L);
void Build(lua_State* L);
void Chat(lua_State* L);
void InfoCard(lua_State* L);
void Templates(lua_State* L);
void TemplateLists(lua_State* L);
void Placement(lua_State* L);
// UI/Input/InputGlue.cpp
void Confirm(lua_State* L);
void CommandUnit(lua_State* L);
void MinimapAlerts(lua_State* L);
void Formation(lua_State* L);
void View(lua_State* L);
void Camera(lua_State* L);
// UI/Front/FrontGlue.cpp
void FrontGame(lua_State* L);
void FrontMenu(lua_State* L);
// GlueData.cpp, GlueOptions.cpp
void Economy(lua_State* L);
void Session(lua_State* L);
void Score(lua_State* L);
void Specbar(lua_State* L);
void UnitValues(lua_State* L);
void BuildTables(lua_State* L);
void RangeFilters(lua_State* L);
void RangeLooks(lua_State* L);
void BuildKeys(lua_State* L);
void BuildKeyTables(lua_State* L);
void Sound(lua_State* L);
void Strategic(lua_State* L);
void Options(lua_State* L);
void OptionRows(lua_State* L);
void OrderLines(lua_State* L);

} // namespace KT1::HudGlue

#endif
