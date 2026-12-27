/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a winged aircraft never stands still in the air (playtest bugs 17 and 39, owner 2026-12-26). Engine-free, tested in Test/AirMove.
// DESIGN, not the original's: there a plane brakes to rest over its point and sinks straight down (docs/movement/AIR-MOVEMENT.md, O1 to O3).
// Ours flies along its nose at its least speed or more: with nowhere to go it circles its point, and it loses speed only with its height,
// gliding onto its landing spot. Lengths are elmos, turns radians; speeds and turns are both a second or both a step.

#ifndef KT1_CORE_AIRMOVE_KEEP_FLYING_H
#define KT1_CORE_AIRMOVE_KEEP_FLYING_H

#include <algorithm>

namespace KT1::Core::AirMove {

inline constexpr float LOITER_SLACK = 1.3f;        // DESIGN: the circle flown, of the tightest it can turn
inline constexpr float REACH_SHARE = 0.98f;        // DESIGN: of the turning circle, that a point ahead has to lie outside
inline constexpr float GLIDE_SECONDS = 2.0f;       // DESIGN: the glide starts this many seconds of flight at the least speed from the spot
inline constexpr float GLIDE_NEAREST = 0.7f;       // DESIGN: or, already lined up, from this share of that
inline constexpr float GLIDE_ALIGNED = 0.97f;      // DESIGN: the cosine of nose and way it starts at (14 degrees)
inline constexpr float GLIDE_LEAST = 0.12f;        // DESIGN: of the least speed, so it never sits just short of the spot
inline constexpr float GLIDE_TOUCH = 2.0f;         // DESIGN: elmos from the spot it is down at

struct FlatWay { float x = 0, z = 0; };

inline float TightestTurn(float speed, float turn) { return speed / std::max(turn, 1e-6f); }
inline float LoiterRadius(float least, float turn) { return LOITER_SLACK * TightestTurn(least, turn); }

// Round a point: along the circle on the side it already flies, more inwards the further out it is. to: from the aircraft to the point,
// dist its length; fwd: the nose (length 1)
inline FlatWay LoiterWay(FlatWay to, float dist, FlatWay fwd, float radius) {
	if (!(dist > 1e-3f)) return fwd;
	const FlatWay in{to.x / dist, to.z / dist};
	const float side = (fwd.x * -in.z + fwd.z * in.x >= 0.0f) ? 1.0f : -1.0f;
	const float pull = std::clamp((dist - radius) / radius * 2.0f, -1.0f, 3.0f);
	return {-in.z * side + in.x * pull, in.x * side + in.z * pull};
}

// Whether turning towards the point gets there: it lies outside the circle the aircraft would turn on
inline bool ReachedByTurning(FlatWay to, FlatWay fwd, float turnRadius) {
	const float off = to.x * fwd.z - to.z * fwd.x;
	return to.x * to.x + to.z * to.z >= 2.0f * REACH_SHARE * turnRadius * (off < 0.0f ? -off : off);
}

// To a point: at it, or straight on for now. With the point behind it flies out two turning circles first, so that it comes round to it, and
// far enough for runUp: the way wanted straight in to the point (0: none). A point ahead inside its turning circle is passed first
inline FlatWay PointWay(FlatWay to, FlatWay fwd, float turnRadius, float runUp) {
	const float out = std::max(2.0f * turnRadius, runUp + turnRadius);
	if (to.x * fwd.x + to.z * fwd.z < 0.0f) return to.x * to.x + to.z * to.z >= out * out ? to : fwd;
	return ReachedByTurning(to, fwd, turnRadius) ? to : fwd;
}

// Lined up and near enough to start down. align: the cosine between the nose and the way to the spot; run: the length of the glide
inline bool GlideStarts(float dist, float align, float run) { return align >= GLIDE_ALIGNED && dist <= run && dist >= GLIDE_NEAREST * run; }

// The share of the glide that is left: its height and its speed fall together with it
inline float GlideShare(float dist, float from) { return from > GLIDE_TOUCH ? std::clamp((dist - GLIDE_TOUCH) / (from - GLIDE_TOUCH), 0.0f, 1.0f) : 0.0f; }

// The speed in the glide; no more than still turns onto the spot (sine: of the angle between nose and way, 1 when the spot is behind)
inline float GlideSpeed(float least, float share, float dist, float sine, float turn) {
	const float speed = least * std::max(share, GLIDE_LEAST);
	const float fits = sine > 1e-3f ? turn * dist / (2.0f * sine) : speed;
	return std::min(std::min(speed, std::max(fits, least * GLIDE_LEAST * 0.5f)), std::max(dist, 0.0f));
}

} // namespace KT1::Core::AirMove

#endif
