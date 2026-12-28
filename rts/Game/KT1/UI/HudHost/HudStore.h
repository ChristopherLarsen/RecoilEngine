/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface: the HUD's shared store WG.hud and the HUD core's stand-in widget (LuaUI/Widgets/hud_core.lua and hud_status.lua
// before; LUA-FREE U01): the document, the profile, the layout and scale, the dialogs, the hide-UI switch, the engine minimap's
// place, the selection event and the status line. WG.hud stays a Lua table of C functions and fields while widgets in Lua read it.
//   Spring.KT1.HudHost.Core(WG, Spring) -> the widget; nothing with the mod option hud_off=1

#ifndef KT1_UI_HUD_CORE_H
#define KT1_UI_HUD_CORE_H

struct lua_State;

namespace KT1::HudCore {

int LCore(lua_State* L);
bool BlocksGameMenu(lua_State* L, bool fieldFocused = false);   // the foreground Bulkhead menu yields to modal and text input

} // namespace KT1::HudCore

#endif
