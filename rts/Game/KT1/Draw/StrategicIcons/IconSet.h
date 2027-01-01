/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: the one icon set both "icons" and "minimapunits" draw from, and what the HUD asks of it (LUA-FREE H01,
// UNITDRAW §4.4; steps D01 and D02 write the bodies). System "Icons" owns it and updates it before its ScreenEffects draw, from this frame's facts:
// rebuilt on unit create, destroy, sight, radar, selection, hover, cloak, option and switch changes, never per frame.
// Inputs from other families come through DrawContext: the selection and the pointer from FrameFacts.
// Lua: Spring.KT1.Icons (IconsBridge.h).

#ifndef KT1_DRAW_ICON_SET_H
#define KT1_DRAW_ICON_SET_H

#include <cstdint>
#include <span>
#include <string>

#include "Game/KT1/Core/IconLexicon/HudOptions.h"
#include "Game/KT1/Core/IconLexicon/IconHud.h"
#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Host/DrawView.h"

namespace KT1::Icons {

const Core::IconLexicon::IconState& Set();
const Core::IconLexicon::IconConfig& Config();
const Core::IconLexicon::IconClass* ClassOf(int defId);   // made at Start from def data; null: unknown def
std::span<const Core::IconLexicon::IconClass> Classes();  // by def id

const Core::IconLexicon::HudOptions& Options();
void SetOptions(const Core::IconLexicon::HudOptions& options);   // a differing set marks the whole set

float SwitchDistance();                                    // the config's, scaled by the level-of-detail option
bool PastSwitch();                                         // as of the last update

// the boxes of the drawn icons in draw order, projected when asked and kept for the frame
std::span<const Core::IconLexicon::IconRect> Rects();
int HitAt(int x, int y);                                   // view px, y up: the topmost box's unit, -1
float Below(int unitId);                                   // px from a unit's point down to the foot of its drawn icon; 0: no full icon drawn
bool Frame(int unitId, Core::IconLexicon::IconRect& out);   // the pointer's frame round its drawn icon, a radar contact's too; false: none drawn
int Hovered();                                             // the unit under the pointer in the icon view, -1
void SetPaused(bool paused);                               // draw nothing (tests, cost comparison)
bool Paused();
bool FlickerTest(int unitId);                              // start the damage blink (parity I-9); false: the unit has no icon

// the HUD's icon markup (WG.iconLex HudRml and UnitHudRml): "" for no def, no unit, or a key not in the atlas;
// team below 0: the viewer's
std::string Markup(int defId, int px, int team, const Core::IconLexicon::Badges& badges);
std::string UnitMarkup(int unitId, int px);               // with the unit's live badges
// for the minimap layer, which reads the units itself: false while the set's system does not run or cannot draw
bool Running();
// what the set reads of one unit (`selected` left false); false: dead or not seen
bool ReadUnit(const DrawView& view, const ViewerView& who, int id, Core::IconLexicon::IconUnitFacts& out);
// appends the structures destroyed out of the viewer's sight, which no unit id names any more
void ReadGone(const DrawView& view, const ViewerView& who, std::vector<Core::IconLexicon::IconUnitFacts>& out);
Core::IconLexicon::Paint TeamPaint(const DrawView& view, const ViewerView& who, int team, bool minimap);
const std::string* EngineIconType(int defId);             // the def's engine icon type before the swap; null: not swapped
const char* Kind(int unitId);                             // "full", "contact", or null: no icon
int KindCount();
// RND-006 R10: whether the unit's icon is drawn with the selection rim (white; hovered, the body colour); drawn: whether it has a drawn icon at all
bool SelectedRim(int unitId, bool& drawn);
const char* Failure();                                    // why nothing draws; null: it draws

} // namespace KT1::Icons

#endif
