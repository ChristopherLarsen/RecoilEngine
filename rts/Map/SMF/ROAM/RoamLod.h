/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>

namespace RoamLod {

// Retain ROAM's close-distance band without missing a camera jump across it.
// Use the same bounded distances when deciding whether to reclaim distant triangles.
inline float DistanceRatio(float previous, float current) {
	constexpr float close = 500.0f;
	return std::max(previous, close) / std::max(current, close);
}

} // namespace RoamLod
