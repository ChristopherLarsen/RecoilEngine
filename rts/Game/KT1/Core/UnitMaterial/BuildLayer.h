/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>

namespace KT1::Core::UnitMaterial {

// Model-space height supports buried foundations and offset pivots. Zero remaining disables the effect.
struct BuildLayer {
	float remaining = 0, base = 0, inverseHeight = 0;
};

inline BuildLayer ConstructionLayer(float progress, float base, float height) {
	if (progress >= 1.0f || height <= 0.0f) return {};
	return {1.0f - std::max(0.0f, progress), base, 1.0f / height};
}

} // namespace KT1::Core::UnitMaterial
