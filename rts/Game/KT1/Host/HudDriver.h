/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: what drives the native HUD panels from LuaUI's widget handler (Host/HudKit.h, Doors; lib/hud_driver.lua and
// lib/hud_native.lua before). A panel whose widget file is gone gets a stand-in widget here, a table of C functions at that
// widget's layer, so the order among the widgets still in Lua stays; a panel whose widget file is still in the archive is driven
// by that widget. What a panel asks of HUD parts that are still Lua ("effects") is run right after the native call.
//   Spring.KT1.HudHost.Widgets(WG, Spring, data, only) -> the stand-in widgets in layer order
//   Spring.KT1.HudHost.Bind(WG, Spring, name, onRelease, onTake) -> { Step, Event, Active, asks }: a widget's own panel

#ifndef KT1_HOST_HUD_DRIVER_H
#define KT1_HOST_HUD_DRIVER_H

struct lua_State;

namespace KT1::HudDriver {

int LWidgets(lua_State* L);
int LBind(lua_State* L);

} // namespace KT1::HudDriver

#endif
