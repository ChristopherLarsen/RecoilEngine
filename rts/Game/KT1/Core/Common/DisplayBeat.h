/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: what the screen and the sound do 30 times a second, whatever the sim rate is (SIM-10HZ-PLAN).
// Standard library only.

#ifndef KT1_CORE_COMMON_DISPLAY_BEAT_H
#define KT1_CORE_COMMON_DISPLAY_BEAT_H

#include <cstdint>

namespace KT1::Core {

inline constexpr int DISPLAY_RATE = 30;                          // KT1 lint: allow frame-literal the engine's own "roughly 30 Hz"
inline constexpr float DISPLAY_BEAT_S = 1.0f / DISPLAY_RATE;     // the listener and the info textures, between two sim steps
inline constexpr int DISPLAY_BEAT_MS = 1000 / DISPLAY_RATE;      // the sound thread's sleep

// sim steps to steps of 30 a second, fractions kept: for an easing whose factor was set per step at 30
constexpr float DisplaySteps(float steps, int32_t stepsPerSecond) {
	return stepsPerSecond == DISPLAY_RATE ? steps : steps * (static_cast<float>(DISPLAY_RATE) / static_cast<float>(stepsPerSecond));
}

} // namespace KT1::Core

#endif
