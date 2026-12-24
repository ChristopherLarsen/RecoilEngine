/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: PerStep - values that belong to one step and were set at 30 steps a second, for another rate.
// Rate (Rate.h) turns seconds into steps at run time. These turn what a rule holds a step (a speed limit, a share kept, a load) into
//   the same thing a second, with the rate given by the caller, so a constant can use them. Every one is the identity at 30.
// No engine include, no allocation.

#ifndef KT1_CORE_COMMON_PER_STEP_H
#define KT1_CORE_COMMON_PER_STEP_H

#include <cstdint>

namespace KT1::Core::PerStep {

constexpr int32_t SET_AT = 30;   // KT1 lint: allow frame-literal the rate these values were set at

// a way or an angle a step: the same a second
constexpr float Speed(float perStep, int32_t stepsPerSecond) {
	return perStep * (static_cast<float>(SET_AT) / static_cast<float>(stepsPerSecond));
}
// the square of a way a step
constexpr float SpeedSq(float perStepSq, int32_t stepsPerSecond) { return Speed(Speed(perStepSq, stepsPerSecond), stepsPerSecond); }

// the most a step may do: the same load a second, rounded up; 0 stays 0
constexpr int32_t Budget(int32_t perStep, int32_t stepsPerSecond) {
	return perStep <= 0 ? perStep : static_cast<int32_t>((static_cast<int64_t>(perStep) * SET_AT + stepsPerSecond - 1) / stepsPerSecond);
}

// the share of a value kept a step: the same share a second. Whole powers only, so every client gets the same bits: the rate must
// divide 30
constexpr float Keep(float perStep, int32_t stepsPerSecond) {
	float keep = perStep;
	for (int32_t n = SET_AT / stepsPerSecond; n > 1; --n) keep *= perStep;
	return keep;
}

// frames of travel ahead, for a way a step: not rounded, so the distance is the same
constexpr float Ahead(float frames, int32_t stepsPerSecond) {
	return frames * (static_cast<float>(stepsPerSecond) / static_cast<float>(SET_AT));
}

// the frames of 30 a second one step stands for, and the i-th of them, for what is made on certain frames. The rate must divide 30
constexpr int32_t InStep(int32_t stepsPerSecond) { return SET_AT / stepsPerSecond; }
constexpr int32_t FrameOf(int32_t step, int32_t i, int32_t stepsPerSecond) { return step * InStep(stepsPerSecond) + i; }

// a value on its way to `dest` by so much a frame, never past it; true: it is there
constexpr bool Toward(float& value, float dest, float perFrame, int32_t stepsPerSecond) {
	const float delta = dest - value, step = Speed(perFrame, stepsPerSecond);
	const bool there = (delta < 0 ? -delta : delta) <= step;
	value = there ? dest : value + (delta < 0 ? -step : step);
	return there;
}

} // namespace KT1::Core::PerStep

#endif
