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

// PARITY:CUnitMotion.cpp:2856-2883, CAiPathSpline.cpp:1385-1388 how fast a hover unit's body turns: at its facing rate towards the
// direction of its path, which turns at a rate of its own. So on the way it is the slower of the two; standing, the facing
// rate alone (parity row MO7a). Any one unit of angle.
inline constexpr float BodyTurnRate(float pathRate, float facingRate, bool underWay) {
	return (underWay && pathRate < facingRate) ? pathRate : facingRate;
}

// F1 crowding (KT1-FACTORY-FINAL P5, FAF 3840: settled tanks 0.135 D apart, KT1 0.0095 D, overlapping): SupComGoRound makes an
// idle unit a fixed obstacle to a pushing mover. When both units of an overlapping pair are idle, neither would move and the
// static response scales with the collider's speed (0 at rest), so the overlap stayed for good. Two idle overlapping units
// take the ordinary mutual push instead; an idle unit still holds against a mover, and nothing changes for a near miss.
inline bool HoldsInPair(bool holds, bool otherHolds, bool overlapping, bool idleSeparate) {
	return holds && !(idleSeparate && otherHolds && overlapping);
}

// PTH-002 R8 (pr-move-88): a unit's place of rest does not move until it is given a new order. Of two idle units that overlap the one
// that has been idle longer keeps its place and the other takes the push; both do when they came to rest in the same step.
// restSince: the step each one's idleness began, NOT_RESTED while it has not been seen idle yet. otherGivesWay: the pair is idle and the
// other one can be pushed by this one. If it can not (a commander teleported onto a tank is too heavy), this one has to make room, or the
// two would stand in each other for good (pr-move-90)
inline constexpr int NOT_RESTED = 0x7fffffff;
inline bool RestedFirst(int restSince, int otherSince, bool otherGivesWay, bool restFirst) {
	return restFirst && otherGivesWay && restSince < otherSince;
}

// MO3a: held by its script or by its task: no push moves it, whatever else holds
inline bool StandsFast(bool motionLock, bool taskHold) { return motionLock || taskHold; }

// PARITY: a ship gives and takes no push from a ship (Sim::DoCollisionsFor, sim/Sim.cpp:26673: a naval owner's pass ends at once);
// only steering keeps two of them apart. So contact of two ships under way moves neither (parity row MO3a). One that stands stays an
// obstacle to a ship under way, as every idle unit is (SupComGoRound).
inline constexpr bool ShipsPass(bool ship, bool otherShip, bool otherUnderWay) {
	return ship && otherShip && otherUnderWay;
}

// PTH-002-J (L21586, seed 3): does a standing unit ahead count as an obstacle, so that a step loses its part into it? Outside the
// crowd at the goal always. Inside it a unit still driving goes on between the others (fixes 9 to 11: stopping it there broke
// PTH-004-A and MOV-018-F), but one whose order has ended and that only rolls out stops at the contact: it has nowhere to get to,
// and what it overlapped was pushed apart again after both had come to rest.
inline bool StandingStops(bool outsideGoalCrowd, bool driving, bool rolling, bool coastStops) {
	return outsideGoalCrowd || (coastStops && !driving && rolling);
}

// PTH-009-B (L21586, seeds 1 and 2): a tank right against a standing engineer shares map squares with it though the two do not
// overlap, and the engine refuses every step into a new square there, the one along the engineer's side too. Such a step is taken
// when it brings the two no closer: from (dx, dz), the mover's place seen from the standing unit, by the step (sx, sz), elmos. A
// step along the side is rounded to the position grid, so it may lose a hundredth of an elmo.
inline bool KeepsOff(float dx, float dz, float sx, float sz) {
	constexpr float GRID_LOSS = 0.01f; // DESIGN: the rounding of one step
	const float dist = std::sqrt(dx * dx + dz * dz);
	const float next = std::sqrt((dx + sx) * (dx + sx) + (dz + sz) * (dz + sz));
	return next >= dist - GRID_LOSS;
}

// PTH-004-B: a tank before an opening between two parked ones, 24 elmos wide for its 16, shared map squares with one of them and every
// step in was refused until its order ended. Such a step is taken when the footprints as they really stand are still apart after it.
// PARITY: in the original a mobile unit never refuses another's step (ClosedIn below). reach: the two half footprints together
inline bool StaysClear(float dx, float dz, float sx, float sz, float reach) {
	return std::fabs(dx + sx) >= reach || std::fabs(dz + sz) >= reach;
}
// PTH-004-A (seed 6): a tank that had clipped a parked one's corner while it turned, 1.4 elmos over its side, had every step refused until its
// order ended: the one along that side too, which leads a little nearer to its centre. Two that overlap already: a step that makes the overlap
// no deeper is taken. The depth is that of the shallower side, the way out. PARITY: in the original a mobile unit never refuses another's step
inline bool NoDeeper(float dx, float dz, float sx, float sz, float reach) {
	constexpr float GRID_LOSS = 0.01f; // DESIGN: the rounding of one step
	const auto depth = [reach](float x, float z) { return std::fmin(reach - std::fabs(x), reach - std::fabs(z)); };
	const float now = depth(dx, dz);
	return now > 0.0f && depth(dx + sx, dz + sz) <= now + GRID_LOSS;
}
// PTH-004-A (seed 6): how far two footprints are into each other as they really stand, on the shallower side; 0 when they are apart. A step leads
// out of the parked units when it takes at least one such overlap back and makes none deeper, that of a unit not yet touched among them.
// PARITY: in the original no step is refused for a mobile unit (ai/CAiSteeringImpl.cpp:906-910); which step ours takes is DESIGN
inline float OverlapDepth(float dx, float dz, float reach) {
	return std::fmax(0.0f, std::fmin(reach - std::fabs(dx), reach - std::fabs(dz)));
}
struct WayOut {
	static constexpr float ROUNDING = 0.002f; // DESIGN: the rounding of a place on a map of 32 km
	bool shrinks = false, deepens = false;
	void Look(float dx, float dz, float sx, float sz, float reach) {
		const float now = OverlapDepth(dx, dz, reach), next = OverlapDepth(dx + sx, dz + sz, reach);
		shrinks = shrinks || next < now - ROUNDING;
		deepens = deepens || next > now + ROUNDING;
	}
	bool Leads() const { return shrinks && !deepens; }
};
// The step (sx, sz) without its part into that unit: along the side it is at. false: they overlap already, so there is no side.
inline bool AlongSide(float dx, float dz, float& sx, float& sz, float reach) {
	if (StaysClear(dx, dz, sx, sz, reach))
		return true;
	if (std::fabs(dx) >= reach)
		sx = 0.0f;
	else if (std::fabs(dz) >= reach)
		sz = 0.0f;
	else
		return false;
	return true;
}

// A step along a parked unit's side that leads away from where the unit goes gets it past nothing: a tank before an engineer at work in the
// only gap slid off its line, touched it askew and shoved it out, and the way back to its line was a slide as well (PROBE-MOVE2-WORKER-ONLY-WAY,
// L23184). So the slide has to lead to where it is past. All along the side: step: the sideways step; to: the way to one of its next path points
// or its goal; from: the mover's place seen from the parked unit; reach: the two half footprints together
inline constexpr bool SlidesOn(float step, float to, float from, float reach) {
	return step * to > 0.0f && (from + to >= reach || from + to <= -reach);
}

// MO14 (L22070): a unit a landed commander leans on is pushed at but held by its neighbours. It counts as moving and never gets
// anywhere, so only one that drives for an order of its own is not standing in the way.
inline bool StandsInTheWay(bool moving, bool driving) { return !moving || !driving; }

// MO14: a commander that lands by teleport between four standing tanks shares map squares with all of them. No step leads away from
// every one, so each was refused and it never left. PARITY: in the original a mobile unit never refuses another's step, they only push
// (ai/CAiSteeringImpl.cpp:906-910, sim/Sim.cpp DoCollisionsFor). at(i): the mover's place seen from the i-th unit, elmos. Closed in: no
// direction gains on all of them, that is, the places do not fit in one open half-plane.
template <typename At>
inline bool ClosedIn(int count, const At& at) {
	if (count < 2)
		return false;
	for (int i = 0; i < count; ++i) {
		const auto a = at(i);
		bool all = true;   // all the others lie less than half a turn to one side of this one
		for (int j = 0; j < count && all; ++j) {
			const auto b = at(j);
			const float cross = a.x * b.z - a.z * b.x;
			all = cross > 0.0f || (cross == 0.0f && a.x * b.x + a.z * b.z > 0.0f);
		}
		if (all)
			return false;
	}
	return true;
}

// Unit jitter (owner 2026-12-19: units vibrate in place in a clump). Two standing units that overlap (neither driving) settle as
// in the original: a push straight apart, never sideways, and none under a penetration of 0.001 (PARITY: Sim DoCollisionsFor);
// each takes its mass share of the penetration, and the summed step is capped at 0.2 of top speed a frame (PARITY: CUnitMotion
// AddImpulse kSurfaceImpulseSpeedScale). Ours had a slide along the unit's right axis whose sign flips with the side of the
// other unit, and a push of at least 1 elmo however small the overlap, so a clump never came to rest.
inline constexpr float SETTLE_MIN_PEN = 0.001f;   // PARITY: DoCollisionsFor, smaller penetrations are no collision
inline constexpr float SETTLE_SPEED_SHARE = 0.2f; // PARITY: AddImpulse, kSurfaceImpulseSpeedScale

// The step one pair gives the unit: its share (the other's mass over the pair's) of the penetration, 0 under the threshold.
inline float SettleStep(float penetration, float share) {
	if (!(penetration >= SETTLE_MIN_PEN))
		return 0.0f;
	share = (share < 0.0f) ? 0.0f : ((share > 1.0f) ? 1.0f : share);
	return penetration * share;
}

// The scale on the summed steps of n overlapping pairs: their mean (a sum would overshoot in a packed clump and rock it,
// a Jacobi step on a crowd of six neighbours), cut to the speed cap. len is the length of the sum.
inline float SettleScale(float len, int n, float maxSpeed) {
	if (n <= 0 || !(len > 0.0f))
		return 0.0f;
	const float mean = len / float(n);
	const float cap = maxSpeed * SETTLE_SPEED_SHARE;
	return ((mean > cap) ? cap : mean) / len;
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

// MO3: the speed of a unit that comes up behind another one driving its way: no more than it can brake to the other's before they touch.
// along: how far ahead the other one is, lat: how far off this one's line, halves: both half widths. Below zero: no cap.
// PARITY: faf-re CAiSteeringImpl.cpp:568-582, 667-674, Unit::IsHigherPriorityThan: the one behind sees a collision with the one ahead, whom it
// does not outrank, and brakes until they no longer close
inline float BehindCap(float along, float lat, float halves, float margin, float speed, float top, float decRate) {
	if (along <= 0.0f || std::fabs(lat) >= halves || speed >= top)
		return -1.0f;
	const float cap = BrakeAllow(speed, decRate, along - halves - margin);
	return cap < top? cap: -1.0f;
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

// PARITY: CAiPathSpline.cpp:141-142 the sideways grip of a surface unit: its own steer force, else its acceleration. Any one unit.
inline constexpr float SideGrip(float steerForce, float acceleration) {
	return (steerForce > 0.0f)? steerForce: acceleration;
}

// PARITY: CAiPathSpline.cpp:1424-1437 what is left of the last step (lastX, lastZ) across the travel direction (dirX, dirZ), a unit
// vector: it shrinks by at most grip a frame and is gone when no more than that is left.
inline void SideCarry(float lastX, float lastZ, float dirX, float dirZ, float grip, float& outX, float& outZ) {
	const float along = lastX * dirX + lastZ * dirZ;
	const float x = lastX - dirX * along, z = lastZ - dirZ * along;
	const float l = std::sqrt(x * x + z * z);
	const float keep = (l > grip)? (l - grip) / l: 0.0f;
	outX = x * keep;
	outZ = z * keep;
}

// PARITY: CAiPathSpline.cpp:1500-1505 the whole step, forwards and sideways together, is at most the top speed. Without it a unit that slides
// in a turn gains speed at every step: forwards at full speed and the slide on top (FRM-001-E: 2.5 grew to 13 round a place inside its turn).
// limit: the top speed of the step, or the way forwards where that is more (a unit still braking down to a lower speed)
inline void StepCap(float& x, float& z, float limit) {
	const float sq = x * x + z * z;
	if (limit <= 0.0f || sq <= limit * limit) return;
	const float k = limit / std::sqrt(sq);
	x *= k;
	z *= k;
}

// Whether the last step's sideways part is the unit's own travel: not when it was a step onto the line of a gap (linedUp), which ends there.
inline constexpr bool CarriesSide(bool linedUp) { return !linedUp; }

} // namespace KT1::Core::Move

#endif
