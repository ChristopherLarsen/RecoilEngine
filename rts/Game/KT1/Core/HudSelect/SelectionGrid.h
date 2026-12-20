/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY (audit-selection-panel): the selection strip's tile order and counts. Kinds are bucketed by class in a fixed
// order (other, land, air, naval, structure, construction), the last bucket a kind matches winning; low-fuel tiles
// come after every kind. A tile shows its count only when it holds more than one unit.
#pragma once

#include <tuple>

namespace KT1::Core::HudSelect::Grid {

enum Bucket { OTHER, LAND, AIR, NAVAL, STRUCTURE, CONSTRUCTION, LOW_FUEL };

struct Kind { bool land = false, air = false, naval = false, structure = false, construction = false; };

inline Bucket BucketOf(const Kind& k) {
	Bucket b = OTHER;
	if (k.land) b = LAND;
	if (k.air) b = AIR;
	if (k.naval) b = NAVAL;
	if (k.structure) b = STRUCTURE;
	if (k.construction) b = CONSTRUCTION;
	return b;
}

// The strip's sort key, smallest first: bucket, then lowest tech, then the larger tile, then def id, then idle before busy.
inline auto Order(Bucket bucket, int tech, size_t count, int def, int sub) {
	return std::make_tuple(static_cast<int>(bucket), tech, -static_cast<long long>(count), def, sub);
}

inline bool ShowCount(size_t count) { return count > 1; }

} // namespace KT1::Core::HudSelect::Grid
