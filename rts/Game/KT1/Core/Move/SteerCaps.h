/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: speed caps and the travel turn step for ground steering (recheck 03-100 #2, #3). No engine include: tested
// engine-free (Test/Move).
// - A bend in the path at a point: the unit rounds it on an arc that passes within the arrival radius of the point, so
//   the arc radius is r = arrival / (1 / cos(d / 2) - 1) for a deflection d, and the speed on it is turnRate x r.
// - Braking into that point at decRate from distance s still reaches the arc speed: sqrt(cap^2 + 2 decRate s).
// - A target at distance D, angle phi off the travel direction, lies inside the turn circle of radius R when
//   D < 2 R sin(phi): the speed is capped at share x turnRate x D / (2 sin phi).
// - The travel direction turns toward the way by at most max(turnRate, speed / turnRadius) a frame.
// Only + - * / and std::sqrt (exact under IEEE 754): no trig, so every client computes the same.

#ifndef KT1_CORE_MOVE_STEERCAPS_H
#define KT1_CORE_MOVE_STEERCAPS_H

#include <cmath>

namespace KT1::Core::Move {

// Traffic queries use a horizontal radius. A passenger can still have an
// active navigator and velocity while crossing above the road.
inline bool GroundTraffic(bool dead, bool carried, bool flying, bool blocking) {
	return !dead && !carried && !flying && blocking;
}

// F1 crowding (KT1-FACTORY-FINAL P5, FAF 3840: settled tanks 0.135 D apart, KT1 0.0095 D, overlapping): SupComGoRound makes an
// idle unit a fixed obstacle to a pushing mover. When both units of an overlapping pair are idle, neither would move and the
// static response scales with the collider's speed (0 at rest), so the overlap stayed for good. Two idle overlapping units
// take the ordinary mutual push instead; an idle unit still holds against a mover, and nothing changes for a near miss.
inline bool HoldsInPair(bool holds, bool otherHolds, bool overlapping, bool idleSeparate) {
	return holds && !(idleSeparate && otherHolds && overlapping);
}

inline constexpr float CORNER_STRAIGHT_COS = 0.98480775f; // DESIGN: cos 10 deg, the queued-corner block's straight-on dead zone
inline constexpr float CORNER_MIN_COS_HALF = 0.05f;       // DESIGN: the same floor on cos(d / 2) as the queued-corner block
inline constexpr float CORNER_MIN_SEC = 1e-3f;            // DESIGN: the same floor on sec(d / 2) - 1 as the queued-corner block
inline constexpr float CORNER_MIN_RADIUS = 1.0f;          // DESIGN: elmos, the same smallest arc as the queued-corner block
inline constexpr float CIRCLE_EPS = 1e-3f;                // DESIGN: a target this near, or this nearly ahead, has no circle cap

// 03-117: approaching in opposite directions, both movers see the same sign
// for the lateral offset. Treat them as in line only if both would do so.
inline constexpr float HeadOnSide(float lateral, float footprint, float otherFootprint) {
	constexpr float inLineShare = 0.125f; // DESIGN: PTH-002-E one eighth of a footprint
	const float smaller = footprint < otherFootprint ? footprint : otherFootprint;
	return lateral > 0.0f && lateral >= smaller * inLineShare ? -1.0f : 1.0f;
}

// the arc speed (elmos/frame) at a point whose legs run in (inX, inZ) and out (outX, outZ), unit 2D vectors; arrival in
// elmos; turnRate in radians a frame. 0 when the legs run straight on (no cap).
inline float PathCornerCap(float inX, float inZ, float outX, float outZ, float arrival, float turnRate) {
	float c = inX * outX + inZ * outZ;
	c = (c < -1.0f)? -1.0f: ((c > 1.0f)? 1.0f: c);
	if (c > CORNER_STRAIGHT_COS)
		return 0.0f;
	// cos(d / 2) from cos d by the half-angle identity
	float cosHalf = std::sqrt((1.0f + c) * 0.5f);
	cosHalf = (cosHalf < CORNER_MIN_COS_HALF)? CORNER_MIN_COS_HALF: cosHalf;
	float sec1 = 1.0f / cosHalf - 1.0f;
	sec1 = (sec1 < CORNER_MIN_SEC)? CORNER_MIN_SEC: sec1;
	float r = arrival / sec1;
	r = (r < CORNER_MIN_RADIUS)? CORNER_MIN_RADIUS: r;
	return turnRate * r;
}

// the highest speed from which braking at decRate (elmos/frame^2) over dist elmos still reaches cap at the point
inline float BrakeAllow(float cap, float decRate, float dist) {
	const float s = (dist > 0.0f)? dist: 0.0f;
	return std::sqrt(cap * cap + 2.0f * decRate * s);
}

// the turn-circle speed cap for a target at (relX, relZ) from the unit travelling along the unit vector (fwdX, fwdZ);
// none (returned as is) for a target on top of the unit or dead ahead or behind
inline float CircleCap(float fwdX, float fwdZ, float relX, float relZ, float turnRate, float share, float none) {
	const float d = std::sqrt(relX * relX + relZ * relZ);
	if (d <= CIRCLE_EPS)
		return none;
	const float cross = fwdX * relZ - fwdZ * relX;
	const float sinPhi = ((cross < 0.0f)? -cross: cross) / d;
	if (sinPhi < CIRCLE_EPS)
		return none;
	return share * turnRate * d / (2.0f * sinPhi);
}

// the travel turn limit (heading units a frame): the def's rate, raised to speed / turnRadius converted by unitsPerRad
inline float TravelTurnLimit(float baseRate, float speed, float turnRadius, float unitsPerRad) {
	if (turnRadius <= 0.0f)
		return baseRate;
	const float r = (speed / turnRadius) * unitsPerRad;
	return (r > baseRate)? r: baseRate;
}

// one frame of the travel heading toward want (16-bit headings, wrapping), by at most limit units
inline short TurnHeadingToward(short cur, short want, int limit) {
	int d = short(want - cur);
	d = (d < -limit)? -limit: ((d > limit)? limit: d);
	return short(cur + d);
}

} // namespace KT1::Core::Move

#endif
