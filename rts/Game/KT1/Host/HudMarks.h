/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: units and places the native world marks read (UI/HudMarks), with the Spring call-outs' own disclosure.

#ifndef KT1_HOST_HUD_MARKS_H
#define KT1_HOST_HUD_MARKS_H

#include "HudUnitReads.h"

namespace KT1::HudMarks {

struct Seen { int unit = 0, def = 0, team = 0; float x = 0, y = 0, z = 0; bool mine = false, allied = false, built = false; };   // mine: of my ally team
std::vector<Seen> Units(lua_State* L, bool (*wanted)(int def));   // Spring.GetAllUnits of the kinds wanted
struct Size { float x = 0, z = 0; };
// an enemy structure is out of sight but its ghost stands for my ally team: alive and seen before, or dead with a ghost
bool GhostStands(lua_State* L, int unit, int def);   // def: as seen, so a reused id is not taken for it
Size Half(int def);                                      // half the footprint, elmos

enum class Relation { None, Own, Allied, Enemy, Neutral };
Relation RelationOf(lua_State* L, int unit);             // None: not seen
std::optional<HudUnits::Spot> BracketPlace(lua_State* L, int unit);   // interpolated model, never a radar position
float ReticleFloor(lua_State* L, int unit);             // lowest height a selection mark may sit at: model bottom, waterline when afloat; -inf: none
float PixelWidth(const HudUnits::Spot& at);              // world units per screen pixel at this depth
bool OnScreen(lua_State* L, int unit, float radius);     // Spring.IsUnitVisible(unit, radius, false)
float ReticleHalf(int unit);                             // half the selection corners' square, from the model at rest (Core/HudMarks/MarkSize.h)
float SelectionSize(int unit);                           // the selection volume's longer ground side, 0: none
float Radius(int unit);

bool InView(float x, float y, float z, float radius);    // Spring.IsSphereInView
HudUnits::Spot BuildPos(int def, float x, float y, float z, int facing);   // Spring.Pos2BuildPos
HudUnits::Spot CameraPos();
Size Map();                                              // elmos
int KeyCode(const std::string& name);                    // of a key's name; 0: none
bool KeyDown(int code);

} // namespace KT1::HudMarks

#endif
