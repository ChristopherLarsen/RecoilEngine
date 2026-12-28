/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/Common/DisplayTypes.h"
#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::PlantFall {

// A contact that just broke a stem. Only the draw side decides whether to spend a particle.
struct RootDust {
	static constexpr int32_t TYPE = DisplayRange::EFFECTS + 36;   // DESIGN: next typed effect after CommanderWarp
	Fx::Vec3 pos;
	float dx, dz;
	int32_t step;
	Fx::SeenMask seen;
};

} // namespace KT1::Core::PlantFall
