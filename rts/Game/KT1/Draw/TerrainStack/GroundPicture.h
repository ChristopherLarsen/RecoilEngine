/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_DRAW_TERRAIN_STACK_GROUND_PICTURE_H
#define KT1_DRAW_TERRAIN_STACK_GROUND_PICTURE_H

#include <cstdint>

#include "Game/KT1/Draw/TerrainStack/TerrainStack.h"

namespace KT1::TerrainStack {

// The overview map's ground as a new GL texture, in the colours of the ground that is drawn; the caller keeps and frees it.
// mapPicture: the map file's own picture, for a map without layers. 0: the ground's layers are not loaded yet, ask again.
// Leaves nothing bound on the active texture unit.
uint32_t MakeGroundPicture(uint32_t mapPicture);

// KT1TerrainStack.cpp: false until it is known what draws the ground; then the layers in use, or null for the engine's own
bool Settled(const Stack*& stack, const Textures*& textures);

} // namespace KT1::TerrainStack

#endif
