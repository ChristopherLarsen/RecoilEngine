/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: Frames30 - the numbers of the stock units, orders and features (Sim/Units, Sim/Features), which count in frames
// of 30 a second, at any sim rate (SIM-10HZ-PLAN step 1c, rows C37 to C59).
// Why: at another rate a wait of N steps, a speed per step and a share kept per step all mean something else. A count goes through
//   Rate::Of30; the rest is here. Every function is the exact identity at 30, so no same-seed hash moves there.
// The rate must divide 30 (30, 15, 10): a step then stands for a whole number of the old frames.
// No engine include, no allocation.

#ifndef KT1_CORE_COMMON_FRAMES30_H
#define KT1_CORE_COMMON_FRAMES30_H

#include <cstdint>

#include "Rate.h"

namespace KT1::Core::Frames30 {

inline constexpr int32_t AT = 30;   // KT1 lint: allow frame-literal the rate the stock numbers were set at

// how many of the old frames one step stands for, and the i-th of them
constexpr int32_t InStep(int32_t stepsPerSecond) { return AT / stepsPerSecond; }
constexpr int32_t FrameOf(int32_t step, int32_t i, int32_t stepsPerSecond) { return step * InStep(stepsPerSecond) + i; }

// frames of travel ahead, for a speed per step: not rounded, so the distance is the same
constexpr float Ahead(float frames, int32_t stepsPerSecond) {
	return stepsPerSecond == AT ? frames : frames * stepsPerSecond / AT;
}
// a speed or a growth per frame, per step
constexpr float PerStep(float perFrame, int32_t stepsPerSecond) {
	return stepsPerSecond == AT ? perFrame : perFrame * AT / stepsPerSecond;
}
// the square of a speed per frame, per step
constexpr float SpeedSq(float perFrameSq, int32_t stepsPerSecond) {
	return PerStep(PerStep(perFrameSq, stepsPerSecond), stepsPerSecond);
}
// the share kept per frame, per step
constexpr float Kept(float perFrame, int32_t stepsPerSecond) {
	float kept = perFrame;
	for (int32_t i = 1; i < InStep(stepsPerSecond); ++i)
		kept *= perFrame;
	return kept;
}

// ---- factories: C37, C38
constexpr int32_t ExitClearEvery(int32_t stepsPerSecond) { return Rate::Of30(8, stepsPerSecond); }
constexpr int32_t YardShutsAfter(int32_t stepsPerSecond) { return 7 * stepsPerSecond; }

// ---- spinning pieces: C39. accel is per frame of 30; divisor is the animation steps a second. True: it has come to rest
inline bool SpinSpeed(float& speed, float dest, float accel, int32_t divisor) {
	const float delta = dest - speed;
	const float step = PerStep(accel, divisor);
	if ((delta < 0 ? -delta : delta) <= step) {   // never past the speed asked for
		speed = dest;
		return speed == 0;
	}
	speed += delta < 0 ? -step : step;
	return false;
}

// ---- units: C41, C42. A blip drifts 1/256 of the way a frame to a new error, picked every 15 slow updates (7.5 s)
constexpr float DamageKept(int32_t stepsPerSecond) { return Kept(0.9f, stepsPerSecond); }
constexpr float ErrorDrift(int32_t stepsPerSecond) { return PerStep(1.0f / 256.0f, stepsPerSecond); }
inline constexpr int32_t ERROR_SLOW_UPDATES = 15;

// ---- orders: C52. Slower than 0.1 elmos a frame counts as standing
constexpr float StandingSq(int32_t stepsPerSecond) { return SpeedSq(0.01f, stepsPerSecond); }

} // namespace KT1::Core::Frames30

#endif
