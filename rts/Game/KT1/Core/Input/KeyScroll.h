/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: edge and keyboard scrolling (port leaf 19-014): the pan and turn a frame's held keys and screen edge give,
// with the speed that grows the longer one is held, and a fast modifier. No engine include.
// The edge band itself is Edge.h, the focus move per second is CameraPan.h; this joins the inputs into one step.

#ifndef KT1_CORE_INPUT_KEY_SCROLL_H
#define KT1_CORE_INPUT_KEY_SCROLL_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Input {

struct KeyScrollConfig {
	float rampSeconds = 1.5f;      // DESIGN: held time until the full boost
	float panBoost = 2.5f;         // DESIGN: pan speed multiple at the end of the ramp
	float turnBoost = 3.0f;        // DESIGN: turn speed multiple at the end of the ramp
	float fastMult = 2.0f;         // DESIGN: the fast modifier (an option row sets it)
};

// how long a pan or turn input has been held; it starts over when nothing is held
struct HeldTime {
	float seconds = 0.0f;
	void Step(bool active, float dt) { seconds = active ? seconds + dt : 0.0f; }
};

inline float RampBoost(float held, float seconds, float full) {
	const float t = seconds > 0.0f ? std::clamp(held / seconds, 0.0f, 1.0f) : 1.0f;
	return 1.0f + (full - 1.0f) * t;
}

struct ScrollInput {
	bool keyLeft = false, keyRight = false, keyUp = false, keyDown = false;
	bool edgeLeft = false, edgeRight = false, edgeUp = false, edgeDown = false;
	bool turnLeft = false, turnRight = false;
	bool fast = false;
};

struct ScrollStep {
	float right = 0.0f, forward = 0.0f;   // pan, in screen-axis units of the speed given: -1..1 before the speed
	float turn = 0.0f;                    // turn, positive to the right
	bool operator==(const ScrollStep&) const = default;
};

inline float AxisOf(bool neg, bool pos) { return (pos ? 1.0f : 0.0f) - (neg ? 1.0f : 0.0f); }

// Keys and edge add on one axis (both held is one push, not two); a diagonal is as fast as a straight line.
// panSpeed and turnSpeed are the player's option values (1: normal). held: the times the caller tracked.
inline ScrollStep ScrollOf(const ScrollInput& in, const HeldTime& panHeld, const HeldTime& turnHeld, const KeyScrollConfig& cfg,
                           float panSpeed, float turnSpeed) {
	float right = std::clamp(AxisOf(in.keyLeft, in.keyRight) + AxisOf(in.edgeLeft, in.edgeRight), -1.0f, 1.0f);
	float forward = std::clamp(AxisOf(in.keyDown, in.keyUp) + AxisOf(in.edgeDown, in.edgeUp), -1.0f, 1.0f);
	const float length = std::sqrt(right * right + forward * forward);
	if (length > 1.0f) {
		right /= length;
		forward /= length;
	}
	const float fast = in.fast ? cfg.fastMult : 1.0f;
	const float pan = panSpeed * fast * RampBoost(panHeld.seconds, cfg.rampSeconds, cfg.panBoost);
	const float turn = AxisOf(in.turnLeft, in.turnRight) * turnSpeed * fast * RampBoost(turnHeld.seconds, cfg.rampSeconds, cfg.turnBoost);
	return {right * pan, forward * pan, turn};
}

} // namespace KT1::Core::Input

#endif
