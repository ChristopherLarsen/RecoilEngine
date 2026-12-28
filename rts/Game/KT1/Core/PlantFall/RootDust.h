/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Contact samples for the renderer only. No event queue or saved state.
#pragma once

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::PlantFall {

struct RootDust {
	Fx::Vec3 pos;
	float dx = 0, dz = 0;
	Fx::SeenMask seen = 0;
};

// DESIGN: bound sight queries before they happen, independent of the viewer and the draw rate.
struct RootQuota {
	static constexpr int32_t LIMIT = 4;
	int32_t step = -1, count = 0;

	int32_t Take(int32_t now) {
		if (step != now) {
			step = now;
			count = 0;
		}
		return count < LIMIT ? count++ : -1;
	}
};

} // namespace KT1::Core::PlantFall
