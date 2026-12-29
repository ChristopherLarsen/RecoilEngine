/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how a model meets ground that is not level, engine-free and tested in Test/Move/GroundStanceTest.cpp.
// A walker's legs reach for the ground under each foot: the foot lies on the ground's slope, hip and knee bend to it, and the body
// comes down only as far as the lowest foot needs. Everything is in the unit's own space: y along the unit's up, 0 at its position.
// Plain arithmetic and square roots only, so every machine gets the same bits.
#ifndef KT1_CORE_MOVE_GROUND_STANCE_H
#define KT1_CORE_MOVE_GROUND_STANCE_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Move::Stance {

struct V3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
constexpr V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Length(V3 a) { return std::sqrt(Dot(a, a)); }

// PARITY: fa lua/footprints.lua:27-38, MaxSlope 0.75 along each axis; along both at once it is the steepest ground a unit can stand on.
// The original has no limit of its own on a tilt (faf-re unit/CUnitMotion.cpp:4631-4691): the paths keep units off steeper ground
constexpr float STEEPEST = 0.75f * 1.41421356f;
constexpr float REACH = 0.995f;       // DESIGN: a leg never straightens out fully
constexpr float FOLD = 0.5f;          // DESIGN: nor folds to less than half its length, while the body can rise instead
constexpr float SLIDE_IN = 0.6f;      // DESIGN: a leg without a knee slides into the body by this share of its height at most
constexpr float SLIDE_OUT = 0.15f;    // DESIGN: and out of it by this share

// the ground's normal from the heights at the four corners of an upright box, half sizes hx, hz; order (+x+z) (-x+z) (+x-z) (-x-z)
inline V3 SlopeNormal(float hx, float hz, const float (&h)[4]) {
	float gx = (h[0] - h[1] + h[2] - h[3]) / (4.0f * hx), gz = (h[0] + h[1] - h[2] - h[3]) / (4.0f * hz);
	const float steep = std::sqrt(gx * gx + gz * gz);
	if (steep > STEEPEST) { gx *= STEEPEST / steep; gz *= STEEPEST / steep; }
	const float inv = 1.0f / std::sqrt(gx * gx + gz * gz + 1.0f);
	return {-gx * inv, inv, -gz * inv};
}

struct Range { float lo = 0.0f, hi = 0.0f; };   // how far the body may go down (lo) and up (hi) for one leg

// a leg of two bones from hip to foot (rise: the hip over the foot, away: across), whose foot has to go up by `lift`
inline Range BentLeg(float upper, float lower, float rise, float away, float lift) {
	const float now = std::sqrt(rise * rise + away * away), a2 = away * away;
	const float longest = std::max(now, REACH * (upper + lower));
	const float shortest = std::min(now, std::max(FOLD * (upper + lower), std::fabs(upper - lower) * 1.01f));   // DESIGN: 1% clear of the point where it cannot fold
	return {std::sqrt(std::max(0.0f, shortest * shortest - a2)) - rise + lift, std::sqrt(std::max(0.0f, longest * longest - a2)) - rise + lift};
}
inline Range SlidingLeg(float rise, float lift) { return {lift - SLIDE_IN * rise, lift + SLIDE_OUT * rise}; }

// how far the body moves so that every leg reaches: not at all when they do, else as little as it can. When no one place suits them
// all, the highest ground counts first: a foot may hang, none goes into the ground. `clear`: the least the body itself needs
inline float BodyShift(const Range* legs, int n, float clear = -1.0e6f) {   // DESIGN: no need of its own
	float lo = clear, hi = 1.0e6f;   // DESIGN: past any height
	for (int i = 0; i < n; ++i) { lo = std::max(lo, legs[i].lo); hi = std::min(hi, legs[i].hi); }
	return std::max(std::min(0.0f, hi), lo);
}

// how far along the unit's own up the ground lies from a point: gap(t) is how much is left once the point has moved by t. A unit that lies
// on a slope moves the point sideways too, to other ground where the slope ends (a crest, a dip), so one look is not enough
template<class Gap> float ToGround(Gap&& gap, float near) {
	float t = gap(0.0f);
	if (std::fabs(t) < near) return t;
	for (int i = 0; i < 8; ++i) {   // DESIGN: settles by two thirds a look on the steepest crest
		const float left = gap(t);
		if (std::fabs(left) < near) break;
		t += left;
	}
	return t;
}

// Stance operates in the unscaled model. Terrain and deck heights are world distances.
// Scale the contact location and convert the distance back, including the sideways travel on banks.
template<class Gap> float ModelGround(float x, float z, float scale, bool upright, float tolerance, Gap&& gap) {
	const auto sample = [&](float t) { return gap(x * scale, z * scale, t); };
	return (upright ? sample(0.0f) : ToGround(sample, tolerance)) / scale;
}

// A low hull overhang can reach the bank before any tread. Keep its actual support vertices
// for slopes along the axes and diagonals. Repeated vertices at UV seams keep the first tie.
struct CrawlerRim {
	V3 point[8];   // DESIGN: the eight directions of a square, one sample each
	bool any = false;
	void Add(V3 p) {
		int i = 0;
		for (int x = -1; x <= 1; ++x) for (int z = -1; z <= 1; ++z) {
			if (x == 0 && z == 0) continue;
			V3& at = point[i++];
			const V3 slope{float(x), -1.0f, float(z)};
			if (!any || Dot(p, slope) > Dot(at, slope)) at = p;
		}
		any = true;
	}
};

// A rigid tread cannot bend into a hollow. Settle only when every support clears the ground,
// and only along the unit's existing normal. One supported end holds up the whole chassis.
template<class Points, class Ground> float CrawlerRise(const Points& points, const Ground& ground, float tolerance) {
	constexpr float DROP = 4.0f;   // DESIGN: at most half a terrain cell of downward travel in model elmos
	float lift = -DROP;
	bool any = false;
	for (const V3& p : points) {
		lift = std::max(lift, ground(p.x, p.z) - p.y);
		any = true;
	}
	return any && std::fabs(lift) > tolerance ? lift : 0.0f;
}

// a body that comes down for a foot out of reach stops where a knee would go into the ground; the foot hangs. need(shift): how far the
// deepest knee is in it then
template<class Need> float KeepKnees(float shift, Need&& need, float near) {
	for (int i = 0; i < 3 && shift < 0.0f; ++i) {   // DESIGN: the knee rises a little more or less than the body does; three looks settle it
		const float in = need(shift);
		if (in < near) break;
		shift = std::min(0.0f, shift + in);
	}
	return shift;
}

// A ridge between knee and ankle can intersect the bent shin even if both ends clear.
// Try lifting this ankle target only, re-solving the leg at each trial. A folded leg can
// move the wrong way, so keep only an improvement and never chase a ridge indefinitely.
template<class Depth> float ShinLift(float length, Depth&& depth, float tolerance) {
	constexpr float LIMIT = 0.25f;   // DESIGN: at most one quarter of the shin in additional target height
	constexpr int TRIES = 3;         // DESIGN: bounded even if the foot cannot reach
	float lift = 0.0f;
	float in = depth(lift);
	for (int i = 0; i < TRIES && in > tolerance; ++i) {
		const float next = std::min(length * LIMIT, lift + in);
		if (next <= lift) break;
		const float after = depth(next);
		if (after >= in) break;
		lift = next;
		in = after;
	}
	return lift;
}

// how far a flat sole goes into ground of normal n when its middle lies on it; across and along: half its width and half its length, as it is turned
inline float SoleIn(V3 across, V3 along, V3 n) { return (std::fabs(Dot(across, n)) + std::fabs(Dot(along, n))) / n.y; }

// Plant tilts the foot around the middle of its sole. The height difference to the low
// vertex then lies along the terrain normal, so divide by its up component for a vertical gap.
inline float PlantedGap(float middle, float low, float normalY) {
	return middle + (low - middle) / normalY;
}

// Fix the support foot and give the swinging one the same change. Retain the stance
// tolerance smoothly at the start and end of a step. No stored phase or contact history.
inline float StrideLift(float left, float right, float tolerance) {
	constexpr float LIMIT = 0.6f;   // DESIGN: model elmos, bounds the correction to a small part of an ankle's height
	const float gap = std::min(left, right);
	return std::clamp(std::clamp(gap, -tolerance, tolerance) - gap, -LIMIT, LIMIT);
}

// Small independent contact corrections after body clearance, in model elmos.
constexpr float CONTACT_LIMIT = 0.30f;   // DESIGN: limit ankle lift and knee displacement (L24488)
inline float StartFade(float walk, float turn, float speed) {
	if (turn > 0.0f || speed <= 0.05f) return 0.0f;   // AraCommander::StepGait's walking threshold
	return 2.0f * std::max(0.0f, std::min(walk, 1.0f - walk));
}
inline float ContactLift(float depth, float tolerance, float fade) {
	return fade * std::clamp(depth - tolerance, 0.0f, CONTACT_LIMIT);
}
inline bool ContactSafe(float before, float after, float shin, float nextShin, float kneeTravel, float tolerance) {
	return after >= 0.0f && after < before && nextShin <= std::max(tolerance, shin) && kneeTravel <= CONTACT_LIMIT;
}

struct Leg { V3 knee, foot; };

// the leg from `hip` bends to bring its foot to `target`, with the knee on the side it is on now (a straight leg: forward)
inline Leg Bend(V3 hip, V3 knee, V3 foot, V3 target) {
	const V3 thigh = knee - hip, line = foot - hip, to = target - hip;
	const float upper = Length(thigh), lower = Length(foot - knee), was = Length(line), want = Length(to);
	if (upper <= 0.0f || lower <= 0.0f || was <= 0.0f || want <= 0.0f) return {knee, foot};
	const V3 dir = to * (1.0f / want);
	const float d = std::clamp(want, std::fabs(upper - lower) * 1.001f, (upper + lower) * 0.9999f);   // DESIGN: clear of both ends
	V3 side = thigh - line * (Dot(thigh, line) / (was * was));
	if (Length(side) < 0.001f * upper) side = {0.0f, 0.0f, 1.0f};   // DESIGN: straight within a thousandth
	side = side - dir * Dot(side, dir);
	const float s = Length(side);
	if (s <= 0.0f) return {knee, foot};
	const float along = (upper * upper - lower * lower + d * d) / (2.0f * d);
	const float out = std::sqrt(std::max(0.0f, upper * upper - along * along));
	return {hip + dir * along + side * (out / s), hip + dir * d};
}

struct Turn { float x = 0.0f, y = 0.0f, z = 0.0f, r = 1.0f; };   // a quaternion

// the shortest turn from one direction to another; none for two that are opposite
inline Turn Between(V3 from, V3 to) {
	const float a = Length(from), b = Length(to);
	if (a <= 0.0f || b <= 0.0f) return {};
	from = from * (1.0f / a); to = to * (1.0f / b);
	const V3 axis{from.y * to.z - from.z * to.y, from.z * to.x - from.x * to.z, from.x * to.y - from.y * to.x};
	const float r = 1.0f + Dot(from, to), n = std::sqrt(Dot(axis, axis) + r * r);
	if (n < 0.001f) return {};   // DESIGN: opposite within a twentieth of a degree
	return {axis.x / n, axis.y / n, axis.z / n, r / n};
}

} // namespace KT1::Core::Move::Stance

#endif
