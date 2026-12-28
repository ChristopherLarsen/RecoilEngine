/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_UI_HUDHOST_DOCUMENT_H
#define KT1_UI_HUDHOST_DOCUMENT_H

#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Core/HudPlaces/MapFace.h"

struct lua_State;
namespace Rml { class ElementDocument; }

namespace KT1 {

// Lua panels share the existing HUD context. The native host owns only the document it opened.
// The wanted look's document, or the glass one when that does not open.
bool OpenHudDocument(lua_State* L, int widgetIndex, Core::HudHost::Look wanted);
// The look that is on screen. Panels branch on this, never on the profile: that is the next match's.
Core::HudHost::Look HudLook();
bool Bulkhead();
Rml::ElementDocument* OwnedHudDocument();
bool CloseHudDocument();

// the native HUD or the front end has the minimap's window: the engine's button of a minimised minimap is neither drawn nor pressed
bool HudHidesMinimapButton();
// the map's shape in its Bulkhead frame; HudPlaces sets it. Without a cut corner in the other looks
const Core::HudPlaces::MapFace& HudMapFace();
bool PressMapTrim(int x, int y, int button, bool busy, bool& consumed);
bool ReleaseMapTrim(int x, int y, int button, bool& consumed);
void SetHudMapFace(const Core::HudPlaces::MapFace& face);

} // namespace KT1

#endif
