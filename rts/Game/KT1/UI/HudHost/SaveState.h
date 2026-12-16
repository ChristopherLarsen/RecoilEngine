/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The interface's own state beside a saved game (docs/engine/SAVELOAD.md; was LuaUI/Widgets/ui_save_state.lua). An engine save keeps
// the synced game, but the interface starts fresh after a load and the engine clears the selection when it saves: this writes
// Saves/<name>.ui.lua with the camera, the selection and what parts of the HUD register, and puts it back after a load.
//   WG.saveState.Save(name), .Register(key, get, set), .Loaded(), .Apply(key, table); the global SaveStateSave for gadgets

#ifndef KT1_UI_HUD_SAVE_STATE_H
#define KT1_UI_HUD_SAVE_STATE_H

#include <string>

struct lua_State;

namespace KT1::SaveState {

bool Queue(const std::string& name); // capture after this update, before the next simulation frame
int LMake(lua_State* L);                // (WG, Spring) -> the stand-in widget

} // namespace KT1::SaveState

#endif
