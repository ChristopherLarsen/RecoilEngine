/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: when the ground step's copy of the quad lists (CrossField.h) is out of date. Engine-free.

#ifndef KT1_CORE_MOVE_CROWD_OUTSIDE_H
#define KT1_CORE_MOVE_CROWD_OUTSIDE_H

#include <cstdint>

namespace KT1::Core::Move {

// counts what may change a unit from outside its own update: a script or a hit runs, a quad list changes
inline uint32_t crowdOutside = 1;

} // namespace KT1::Core::Move

#endif
