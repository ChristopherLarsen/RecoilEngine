/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cmath>

namespace KT1::Core::DrawHost {
	// The remaining distance of the engine's power tween scales as (time left)^exponent.
	// Only the fraction from the last complete frame to the already requested target.
	inline float PanFraction(float ageMs, float leftMs, float exponent) {
		if (!(ageMs > 0 && leftMs > 0 && exponent > 0)
			|| !std::isfinite(ageMs) || !std::isfinite(leftMs) || !std::isfinite(exponent))
			return 0;
		return 1.0f - std::pow(std::max(0.0f, 1.0f - ageMs / leftMs), exponent);
	}
}
