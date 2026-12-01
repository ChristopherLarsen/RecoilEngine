/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_UI_HUDHOST_DOCUMENT_H
#define KT1_UI_HUDHOST_DOCUMENT_H

struct lua_State;

namespace KT1 {

// Lua panels share the existing HUD context. The native host owns only the document it opened.
bool OpenHudDocument(lua_State* L, int widgetIndex);
bool CloseHudDocument();

} // namespace KT1

#endif
