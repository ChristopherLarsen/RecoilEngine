/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_UI_HUDHOST_DOCUMENT_H
#define KT1_UI_HUDHOST_DOCUMENT_H

struct lua_State;
namespace Rml { class ElementDocument; }

namespace KT1 {

// Lua panels share the existing HUD context. The native host owns only the document it opened.
bool OpenHudDocument(lua_State* L, int widgetIndex);
Rml::ElementDocument* OwnedHudDocument();
bool CloseHudDocument();

// the native HUD or the front end has the minimap's window: the engine's button of a minimised minimap is neither drawn nor pressed
bool HudHidesMinimapButton();

} // namespace KT1

#endif
