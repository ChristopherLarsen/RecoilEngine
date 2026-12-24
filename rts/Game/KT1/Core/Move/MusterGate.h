/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1: T3-GATE-A R3 and T3-GATE-Z R4. All dimensions in elmos in the gate's unrotated (+Z exit) frame.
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

namespace Hadean {

// DESIGN (2026-12-24): Ancient Gate R4, S3O abeedb794240. The traversable
// strip uses the narrowest width of the deck, excluding the flared shoulders.
inline constexpr float HEIGHT = 13.88f, CREST = 8.9f, TOE = 39.85f, EXIT = 41.3f;
inline constexpr float W = 7.36f;
inline constexpr float QUADS[] = {
	-W, -TOE, 0, W, -TOE, 0, -W, -CREST, HEIGHT, W, -CREST, HEIGHT,
	-W, -CREST, HEIGHT, W, -CREST, HEIGHT, -W, CREST, HEIGHT, W, CREST, HEIGHT,
	-W, CREST, HEIGHT, W, CREST, HEIGHT, -W, TOE, 0, W, TOE, 0,
};

// DESIGN: the deputy's 9.6 x 9.6 collision box sweeps 6.79 elmos.
// Let the heels and the whole box clear the toe before any turn.
inline constexpr float CLEAR = TOE + 6.8f;

inline bool Markers(float padY, float exitZ) {
	return std::abs(padY - HEIGHT) < 0.001f && std::abs(exitZ - EXIT) < 0.001f;
}

// DESIGN: projected sole support for a straight descent with deputy S3O
// 5fce8c66a19a. Keep the full radius for arbitrary headings on a free move.
inline constexpr float HEEL = 3.46f, TIP = 2.25f;
inline Contact Support(float z, bool driven) {
	const float d = std::abs(z);
	if (d <= CREST) return {HEIGHT, 0};
	const float back = driven ? HEEL : SOLE_RADIUS;
	const float front = driven ? TIP : SOLE_RADIUS;
	if (d >= TOE + back) return {0, 0};
	constexpr float grade = HEIGHT / (TOE - CREST);
	const float sign = z < 0 ? -1.0f : 1.0f;
	if (d > TOE - front) {
		// The heel still rests on the incline while the toe is on the ground.
		const float slope = grade * (TOE + back - d) / (back + front);
		return {front * slope, sign * slope};
	}
	// Rotate about the crest only once the centre reaches it. Tilting sooner
	// lifts the deputy above the bridge. Ease into the grade over half a foot.
	const float t = std::min(1.0f, (d - CREST) / 2.4f);
	const float slope = grade * t * (2.0f - t);
	return {HEIGHT - slope * (d - CREST), sign * slope};
}

} // namespace Hadean

} // namespace KT1::Core::MusterGate
