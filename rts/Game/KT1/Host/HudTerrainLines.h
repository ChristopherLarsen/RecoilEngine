/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the map's contour and shore lines for the HudTerrain panel: built once from the ground (or the map pack's own levels, then
// thinner and fainter), drawn inside Lua's draw call-ins.

#ifndef KT1_HOST_HUD_TERRAIN_LINES_H
#define KT1_HOST_HUD_TERRAIN_LINES_H

#include <string>

namespace KT1::HudTerrainLines {

std::string Build();                              // what the log says of it
void Free();
void OnMap();                                     // inside DrawInMiniMap
void OnGround();                                  // inside DrawWorldPreUnit

} // namespace KT1::HudTerrainLines

#endif
