/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: what drives the native HUD panels from LuaUI's widget handler (Host/HudKit.h, Doors; lib/hud_driver.lua and
// lib/hud_native.lua before). A panel whose widget file is gone gets a stand-in widget here, a table of C functions at that
// widget's layer, so the order among the widgets still in Lua stays; a panel whose widget file is still in the archive is driven
// by that widget. What a panel asks of HUD parts that are still Lua ("effects") is run right after the native call.
//   Spring.KT1.HudHost.Widgets(WG, Spring, data, only) -> the stand-in widgets in layer order
//   Spring.KT1.HudHost.Bind(WG, Spring, name, onRelease, onTake) -> { Step, Event, Active, asks }: a widget's own panel

#ifndef KT1_HOST_HUD_DRIVER_H
#define KT1_HOST_HUD_DRIVER_H

#include <string>

struct lua_State;

namespace KT1::HudDriver {

int LWidgets(lua_State* L);
int LBind(lua_State* L);
// an event of a driven panel with the count values on the top, which the results replace (a true first; false alone: it is off)
int Send(lua_State* L, const char* panel, const char* event, int count);
// the C functions of the "lua" and "take" doors (UI/HudHost/Glue.h): with the bridge, WG and Spring on the top, which it takes;
// false: it has no function of this name. Set once, at the start
using DoorFunctions = bool (*)(lua_State* L, const std::string& door);
void SetDoorFunctions(DoorFunctions run);

} // namespace KT1::HudDriver

#endif
