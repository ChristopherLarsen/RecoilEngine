/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComHeightBlocks.h.

#include "SupComHeightBlocks.h"

#include <algorithm>
#include <cmath>

#include "Ground.h"
#include "Game/KT1/Core/AirMove/HeightBlocks.h"
#include "Sim/Misc/GlobalConstants.h"

namespace {
	KT1::Core::AirMove::HeightBlocks blocks;
}

void SupComHeightBlocks::Changed(const float* corners, int mapx, int mapy, int x1, int z1, int x2, int z2, bool whole)
{
	if (whole) {
		blocks.Reset(mapx, mapy);
		blocks.Refresh(corners, 0, 0, mapx, mapy);
		return;
	}
	blocks.Refresh(corners, x1, z1, x2, z2);
}

float SupComHeightBlocks::Highest(float x, float z, float lookAhead)
{
	const int step = std::min(KT1::Core::AirMove::BlockStep(lookAhead / SQUARE_SIZE, blocks.Most()), blocks.Most());
	if (step < 1)
		return std::max(CGround::GetHeightReal(x, z), 0.0f);
	return std::max(blocks.Max(step, static_cast<int>(std::lrint(x / SQUARE_SIZE)), static_cast<int>(std::lrint(z / SQUARE_SIZE))), 0.0f);
}
