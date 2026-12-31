/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: when the ground step's copy of the quad lists (CrossField.h) is out of date. Engine-free.

#ifndef KT1_CORE_MOVE_CROWD_OUTSIDE_H
#define KT1_CORE_MOVE_CROWD_OUTSIDE_H

#include <cstdint>

namespace KT1::Core::Move {

// counts what may change a unit from outside its own update: a script or a hit runs, a quad list changes
inline uint32_t crowdOutside = 1;

// the unit whose own update runs in the serial ground step. The other units' copies hold only until something else changes them
constexpr int NO_GROUND_STEP = -2, BETWEEN_UNITS = -1;
inline int crowdUnit = NO_GROUND_STEP;

// called where the engine changes what the copy holds of a unit: its place, line, blocking, mover, carrier, life or progress.
// Outside the serial ground step it only reads, so other threads may call it there
// id: the number on the blocking map (GetBlockingMapID), a unit's own; a wreck's is above all of theirs
inline void CrowdTouch(int id)
{
	if (crowdUnit != NO_GROUND_STEP && crowdUnit != id)
		crowdOutside++;
}

} // namespace KT1::Core::Move

#endif
