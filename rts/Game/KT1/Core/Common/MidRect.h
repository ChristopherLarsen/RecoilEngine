/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// DS-000146: a search that keeps units by their mid point must also gather them by it. The mid point can stand off the
// position (hit_mid, a model off its origin), so a rectangle test on the position drops a unit whose mid point is inside.
#include <algorithm>
#include <cmath>

namespace KT1::Core::Common {

// the rectangle holds the point, its edges included
inline bool InRect(float x, float z, float minX, float minZ, float maxX, float maxZ) {
	return x >= minX && x <= maxX && z >= minZ && z <= maxZ;
}

// the radius a unit is filed over in the quad field: never less than the distance to its mid point, so every quad that
// can hold the mid point lists the unit
inline float FiledReach(float volumeReach, float midX, float midY, float midZ) {
	return std::max(volumeReach, std::sqrt(midX * midX + midY * midY + midZ * midZ));
}

} // namespace KT1::Core::Common
