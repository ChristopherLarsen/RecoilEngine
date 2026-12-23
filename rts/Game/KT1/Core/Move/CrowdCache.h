/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 crowd step cost: two copies that change no result (match option kt1crowdfast). Engine-free.

#ifndef KT1_CORE_MOVE_CROWD_CACHE_H
#define KT1_CORE_MOVE_CROWD_CACHE_H

#include <cstdint>

namespace KT1::Core::Move {

// where a unit in the quad field stands and how big it is, kept by unit id beside the quad lists, so a distance test need
// not read the unit. Written wherever the unit's position or radius is (CWorldObject, CSolidObject::Move)
struct QuadMirror { float x = 0.0f, z = 0.0f, r = 0.0f; };

// counts changes of the terrain a footprint test reads (heights, terrain types); a test remembered under an older count is
// dropped
inline uint32_t terrainVersion = 1;

} // namespace KT1::Core::Move

#endif
