/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1: T3-GATE-A R3. All dimensions in elmos in the gate's unrotated (+Z exit) frame.
#pragma once

#include <algorithm>
#include <cmath>

namespace KT1::Core::MusterGate {

// DESIGN: R3 S3O 130d26e2a6b7, deck-profile.json. The lateral move-off orders
// put the deputy over the flush blue shoulders before it heads down the ramp.
inline constexpr float HEIGHT = 4.46f, CREST = 12.0f, TOE = 28.0f;
inline constexpr float HALF_WIDTH = 22.0f;
inline constexpr float QUADS[] = {
	-22, -26.35f, HEIGHT, 22, -26.35f, HEIGHT, -22, CREST, HEIGHT, 22, CREST, HEIGHT,
	-26.82f, -15.484f, HEIGHT, -22, -15.484f, HEIGHT, -26.82f, 15.484f, HEIGHT, -22, 15.484f, HEIGHT,
	22, -15.484f, HEIGHT, 26.82f, -15.484f, HEIGHT, 22, 15.484f, HEIGHT, 26.82f, 15.484f, HEIGHT,
	-22, CREST, HEIGHT, 22, CREST, HEIGHT, -22, TOE, 0, 22, TOE, 0,
};

inline bool Markers(float padY, float exitZ) {
	// DESIGN: tolerate float packing. The previous pad is at 7.515 and its exit at 47.2.
	return std::abs(padY - HEIGHT) < 0.001f && std::abs(exitZ - TOE) < 0.001f;
}

struct Contact {
	float lift;
	float slope; // downhill grade toward the front
};

inline float Height(float z) {
	return HEIGHT * std::clamp((TOE - z) / (TOE - CREST), 0.0f, 1.0f);
}

// DESIGN: the installed Human deputy R2 (30ca6b5861cb) has a 4.567 elmo
// horizontal radius below deck height. Enclose its soles at any heading.
inline constexpr float SOLE_RADIUS = 4.6f;

inline Contact Support(float z) {
	constexpr float R = SOLE_RADIUS;
	const float back = Height(z - R), front = Height(z + R);
	const float slope = (back - front) / (2 * R);
	// The secant supports the feet through the trough. At the crest the deck
	// lies above that line, so lift the contact plane until it touches the break.
	const float lift = (std::abs(z - CREST) < R) ? HEIGHT + slope * (CREST - z) : (back + front) * 0.5f;
	return {lift, slope};
}

} // namespace KT1::Core::MusterGate
