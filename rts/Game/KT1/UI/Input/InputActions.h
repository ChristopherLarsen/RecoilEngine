/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The input layer's side in LuaUI: the stand-in widgets with WG.actions and the key presses, and with the quit question.

#ifndef KT1_UI_INPUT_ACTIONS_H
#define KT1_UI_INPUT_ACTIONS_H

struct lua_State;

namespace KT1::InputActions {

extern const char* const NAME;          // the system that switches both
int LActions(lua_State* L);             // (WG, Spring) -> the widget of the keys; sets WG.actions
int LQuit(lua_State* L);                // (WG, Spring) -> the widget that holds a window close; sets WG.quitConfirm
int LText(lua_State* L);                // (key, arguments) -> the localised text (WG.T)
void ResetKeys(lua_State* L);           // every key back to its default, saved and bound (the front panel's resetkeys)

// a stand-in widget: the table on the top gets what the handler reads
void Name(lua_State* L, const char* name, const char* file, int layer);

} // namespace KT1::InputActions

#endif
