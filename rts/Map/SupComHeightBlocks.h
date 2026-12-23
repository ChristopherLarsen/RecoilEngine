/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: the highest synced ground of every aligned block of squares, for aircraft (Game/KT1/Core/AirMove/HeightBlocks.h).
// Kept up by CReadMap::UpdateHeightMapSynced; derived from the height map alone, so it needs no save.

#ifndef SUPCOM_HEIGHT_BLOCKS_H
#define SUPCOM_HEIGHT_BLOCKS_H

namespace SupComHeightBlocks {
	// corners x1..x2, z1..z2 (inclusive) of the synced height map changed; whole: the map was loaded or replaced
	void Changed(const float* corners, int mapx, int mapy, int x1, int z1, int x2, int z2, bool whole);
	// the highest point (never below the water, height 0) of the block for a look-ahead in elmos; under one map unit: the ground at the point
	float Highest(float x, float z, float lookAhead);
}

#endif
