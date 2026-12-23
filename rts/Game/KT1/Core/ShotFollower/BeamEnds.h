/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// KT1: a wide beam's strip is a flat picture cut off square at both ends. Seen from above, the cut lies as a straight line across the lens
// and across the target. Here the strip's light comes up over its first bit and goes out over its last.

#include <algorithm>
#include <array>

namespace KT1::Core::ShotFollower {

struct BeamEnds { float in = 0, out = 0; };   // elmos from the start until the beam is full, and from there to its end

constexpr float BEAM_FADE_IN = 0.5f, BEAM_FADE_OUT = 0.8f;   // DESIGN: shares of the beam's half width
constexpr float BEAM_FADE_MOST = 0.25f;                      // DESIGN: and never more than this share of its length

// capped: the beam has a round end piece of its own
inline BeamEnds EndsOf(float halfWidth, float length, bool capped) {
	const float most = std::max(0.0f, length) * BEAM_FADE_MOST;
	return {std::min(halfWidth * BEAM_FADE_IN, most), capped ? 0.0f : std::min(halfWidth * BEAM_FADE_OUT, most)};
}

// 0 to 1 at a distance from the start
inline float BeamBright(float at, float length, const BeamEnds& e) {
	const float up = e.in > 0 ? at / e.in : 1.0f, down = e.out > 0 ? (length - at) / e.out : 1.0f;
	return std::clamp(std::min(up, down), 0.0f, 1.0f);
}

// a piece of the strip, cut where the light starts or stops to change: the points in order, `from` first and `to` last
inline std::array<float, 4> BeamCuts(float from, float to, float length, const BeamEnds& e) {
	return {from, std::clamp(e.in, from, to), std::clamp(length - e.out, from, to), to};
}

} // namespace KT1::Core::ShotFollower
