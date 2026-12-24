/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: StepQueue - how fast a joined player's machine runs the steps that wait in its queue (NetCommands.cpp,
//   UpdateNumQueuedSimFrames). The engine's rule was set at 30 steps a second; here it holds the same times at another rate and is
//   the identity at 30. It decides when a step runs, never what it does. No engine include, no allocation.

#ifndef KT1_CORE_MATCH_GUARD_STEP_QUEUE_H
#define KT1_CORE_MATCH_GUARD_STEP_QUEUE_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::StepQueue {

constexpr int32_t SET_AT = 30;   // KT1 lint: allow frame-literal the rate the rule was set at

// steps kept waiting against an uneven line: 2 at 30 steps a second, 0.07 s; at least one, which is 0.1 s at 10
constexpr int32_t Kept(int32_t stepsPerSecond) {
	constexpr int32_t KEPT = 2;   // PARITY:engine
	return std::max(1, (KEPT * stepsPerSecond + SET_AT / 2) / SET_AT);   // DESIGN: to the nearest
}

// The smoothed length of the queue, in steps; `last` below 0: none yet. A shorter queue counts at once, a longer one by a tenth, cut to whole steps of 30 a
// second. So it rises only once the queue is a third of a second longer, at any rate.
inline float Smooth(float last, uint32_t queued, int32_t stepsPerSecond) {
	constexpr float TRUST = 0.1f;   // PARITY:engine
	const float now = static_cast<float>(queued);
	if (last < 0.0f || now < last) return now;
	const float unit = static_cast<float>(SET_AT) / static_cast<float>(stepsPerSecond);
	return std::max(last, std::trunc((last + (now - last) * TRUST) * unit) / unit);
}

// steps to run a second at this game speed: the game's own, faster while more than the kept steps wait
constexpr float RunRate(float speed, float smoothed, int32_t stepsPerSecond) {
	return static_cast<float>(stepsPerSecond) * speed + smoothed - (static_cast<float>(Kept(stepsPerSecond)) * speed);
}

} // namespace KT1::Core::StepQueue

#endif
