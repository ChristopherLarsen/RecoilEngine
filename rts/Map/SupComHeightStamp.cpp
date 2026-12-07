/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: see SupComHeightStamp.h.

#include "SupComHeightStamp.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"

namespace {
	constexpr int CELL = 16;              // DESIGN: heightmap vertices per region side (128 elmos)

	std::vector<std::uint64_t> cells;     // per region: the counter value of the last change touching it
	int vx = 0, vz = 0;                   // vertices per side when the regions were laid out
	int cx = 0, cz = 0;                   // regions per side
	std::uint64_t counter = 0;            // only grows, across games in one process

	bool Laid() { return !cells.empty() && vx == mapDims.mapxp1 && vz == mapDims.mapyp1; }
}

void SupComHeightStamp::Reset()
{
	++counter;
	vx = mapDims.mapxp1;
	vz = mapDims.mapyp1;
	if (vx <= 0 || vz <= 0) { cells.clear(); return; }
	cx = (vx + CELL - 1) / CELL;
	cz = (vz + CELL - 1) / CELL;
	cells.assign(size_t(cx) * size_t(cz), counter);
}

void SupComHeightStamp::Touch(int idx)
{
	++counter;
	if (!Laid())
		Reset();
	if (cells.empty() || idx < 0)
		return;
	const int x = idx % vx, z = idx / vx;
	if (z >= vz)
		return;
	cells[size_t(z / CELL) * size_t(cx) + size_t(x / CELL)] = counter;
}

std::uint64_t SupComHeightStamp::Now() { return counter; }

std::uint64_t SupComHeightStamp::Latest(float x1, float z1, float x2, float z2)
{
	if (!Laid())
		return ~std::uint64_t(0);         // no layout for this map yet: as changed, so nothing is reused
	// CGround::GetHeightReal clamps the point to the map and reads the corners of its square; one square of margin either side
	const float mx = float((vx - 1) * SQUARE_SIZE), mz = float((vz - 1) * SQUARE_SIZE);
	const int sx1 = int(std::clamp(x1, 0.0f, mx) / SQUARE_SIZE) - 1, sx2 = int(std::clamp(x2, 0.0f, mx) / SQUARE_SIZE) + 2;
	const int sz1 = int(std::clamp(z1, 0.0f, mz) / SQUARE_SIZE) - 1, sz2 = int(std::clamp(z2, 0.0f, mz) / SQUARE_SIZE) + 2;
	const int rx1 = std::clamp(sx1, 0, vx - 1) / CELL, rx2 = std::clamp(sx2, 0, vx - 1) / CELL;
	const int rz1 = std::clamp(sz1, 0, vz - 1) / CELL, rz2 = std::clamp(sz2, 0, vz - 1) / CELL;
	std::uint64_t m = 0;
	for (int z = rz1; z <= rz2; ++z)
		for (int x = rx1; x <= rx2; ++x)
			m = std::max(m, cells[size_t(z) * size_t(cx) + size_t(x)]);
	return m;
}
