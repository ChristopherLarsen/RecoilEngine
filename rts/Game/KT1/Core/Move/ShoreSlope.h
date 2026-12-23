/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the slope limit under water (DS-000027, MOV-009 v10 R11). No engine include: tested engine-free (Test/Move).
// FAF's footprint MaxSlope removes the land and seabed layers alike when a cell is steeper than the limit, so an
// amphibious or land unit is blocked by a steep underwater bank exactly as by a dry cliff. A hover unit keeps the water
// layer, so it may still cross a steep stretch, but only where the water over the cell's highest corner is at least its
// floating minimum. Heights are relative to the water surface (0); the minimum is a positive depth.

#ifndef KT1_CORE_MOVE_SHORESLOPE_H
#define KT1_CORE_MOVE_SHORESLOPE_H

namespace KT1::Core::Move {

// PARITY: the original's WaterLand footprints: MinWaterDepth 0.1, in map units (faf-re sim/STIMap.cpp:3126-3205; row MO12)
constexpr float HOVER_MIN_DEPTH = 0.1f * 8.0f;   // elmos

// true: a cell steeper than the class limit is still passable for this class
constexpr bool SteepCellPassable(bool floatsOnWater, float highestCorner, float minDepth = HOVER_MIN_DEPTH) {
	return floatsOnWater && -highestCorner >= minDepth;
}

} // namespace KT1::Core::Move

#endif
