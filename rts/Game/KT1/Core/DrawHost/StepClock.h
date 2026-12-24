/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: StepClock - how far between its last two steps a unit is drawn, 0 to 1 (Game.cpp, StepBlend 2).
// PARITY (faf-re sim/CWldSession.cpp:8866-8912): a clock that runs with real time at the game's speed. A new step takes one off it,
//   so what is left over carries into the next step and the drawing does not restart from the moment a step happened to arrive. It
//   stays within 0 and 1: a late step is waited for on the last whole step, never drawn past it.
// Drawing only: no step reads it. No engine include, no allocation.

#ifndef KT1_CORE_DRAW_HOST_STEP_CLOCK_H
#define KT1_CORE_DRAW_HOST_STEP_CLOCK_H

#include <algorithm>
#include <cstdint>

namespace KT1::Core::DrawHost {

struct StepClock {
	float part = 0.0f;   // of a step

	// one drawn frame: the real seconds since the last one (0 while paused), the steps that ran since, and the steps the game runs a
	// second at its present speed
	constexpr float Draw(float seconds, int32_t steps, float stepsPerSecond) {
		part = std::clamp(part + seconds * stepsPerSecond - static_cast<float>(std::max(steps, 0)), 0.0f, 1.0f);
		return part;
	}
};

} // namespace KT1::Core::DrawHost

#endif
