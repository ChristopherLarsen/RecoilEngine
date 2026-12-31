/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: contact and push between two mobile ground units (DS-000253), engine-free, tested in Test/Move.
// PARITY (faf-re Sim::DoCollisionsFor and CUnitMotion::AddImpulse; community patched original): two surface units touch when
// their collision boxes overlap, not their footprints. The push runs straight along the line between the centres, never
// sideways, and each unit takes the other's share of the pair's mass. Lengths are elmos, speeds elmos a frame.
// Only + - * / and std::sqrt, so every client gets the same bits.

#ifndef KT1_CORE_MOVE_BOX_CONTACT_H
#define KT1_CORE_MOVE_BOX_CONTACT_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "Game/KT1/Core/Common/PerStep.h"
#include "Game/KT1/Core/Move/ContactRoot.h"

namespace KT1::Core::Move {

inline constexpr float BOX_CONTACT_MIN_PEN = 0.001f; // PARITY: DoCollisionsFor, smaller penetrations are no collision
inline constexpr float BOX_PUSH_SIZE_SHARE = 0.5f;   // PARITY: DoCollisionsFor, at least half the owner's longer side

// an upright box on the ground: centre, unit heading (fx, fz) and half extents (hx across, hy up, hz along the heading)
struct ContactBox {
	float x, y, z;
	float fx, fz;
	float hx, hy, hz;
};

// No contact is possible and the boxes are further apart than margin: the cheap test in front of BoxOverlap. hx + hz is never
// less than the box's radius, so nothing that touches is refused.
inline bool BoxesFar(float dx, float dz, float hxA, float hzA, float hxB, float hzB, float margin) {
	const float reach = hxA + hzA + hxB + hzB + margin;
	return dx * dx + dz * dz > reach * reach;
}

// How far a box's corner stands out of the unit's own radius, 0 when the radius holds the box. A search that goes by the radius alone misses a
// neighbour at such a corner: found and lost by turns, it rocks the unit beside it (PTH-002-J, pth_m1 seed 17). PARITY: Sim::DoCollisionsFor
// goes by the collision box
inline float CornerOut(float hx, float hz, float radius) {
	const float out = std::sqrt(hx * hx + hz * hz) - radius;
	return (out > 0.0f)? out: 0.0f;
}
// Whether a search of this reach finds a neighbour at the squared distance: by its radius, or by its box where that stands out
inline bool InContactReach(float distSq, float reach, float radius, float cornerOut) {
	const float r = reach + radius + cornerOut;
	return distSq < r * r;
}

// The overlap on the axis where it is smallest (separating axes: the two headings, their normals and up). Negative: a gap.
inline float BoxOverlap(const ContactBox& a, const ContactBox& b) {
	const float dx = a.x - b.x, dz = a.z - b.z;
	const float along = std::fabs(a.fx * b.fx + a.fz * b.fz);  // |cos| of the angle between the headings
	const float across = std::fabs(a.fx * b.fz - a.fz * b.fx); // |sin|
	const auto least = [](float p, float q) { return (q < p) ? q : p; };

	float pen = a.hy + b.hy - std::fabs(a.y - b.y);
	pen = least(pen, a.hz + b.hz * along + b.hx * across - std::fabs(dx * a.fx + dz * a.fz));
	pen = least(pen, a.hx + b.hx * along + b.hz * across - std::fabs(dx * a.fz - dz * a.fx));
	pen = least(pen, b.hz + a.hz * along + a.hx * across - std::fabs(dx * b.fx + dz * b.fz));
	pen = least(pen, b.hx + a.hx * along + a.hz * across - std::fabs(dx * b.fz - dz * b.fx));
	return pen;
}

// DESIGN (pr-move-89): a step into a unit that stays where it is, the overlap before and after it. Such a step is put back by the push below,
// so it counts as no step: in the original the unit then stands (faf-re ai/CAiPathNavigator.cpp:1833-1888, no step possible).
inline bool StepPutBack(float before, float after) { return after >= BOX_CONTACT_MIN_PEN && after > before; }

// Playtest 32, DESIGN: a single-cell chassis with an end projecting far beyond both the cell and
// the authored body. The centre of a circle that fits across that end must itself lie outside both.
inline bool LongRoot(float across, float along, float bodyLength, float square) {
	return across > 0.0f && across * 2.0f < square && along <= square && bodyLength > 0.0f &&
		along - across > square * 0.5f && along - across > bodyLength * 0.5f;
}

// MOV-018: the fixed rectangle is the union of permanently occupied squares, without the skirt.
// DESIGN: round off the two empty corners at each end of the long base (L25119, X7 f4370).
// Signed overlap of this capsule with a rectangle. If the centre segment crosses the rectangle,
// use the shortest separating translation plus radius. Otherwise find the closest endpoint on
// the rectangle or the closest corner projecting onto the segment, including parallel edges.
template<typename RootLength>
inline float FixedRootOverlap(RootLength rootLength, const ContactBox& root, float cx, float cz, float hx, float hz) {
	const float x = root.x - cx, z = root.z - cz;
	const float arm = root.hz - root.hx;
	const float ax = std::fabs(root.fx), az = std::fabs(root.fz);
	const float inside = std::min({
		hx + ax * arm - std::fabs(x), hz + az * arm - std::fabs(z),
		hx * az + hz * ax - std::fabs(x * root.fz - z * root.fx)
	});
	if (inside >= 0.0f)
		return root.hx + inside;
	const auto endGap = [&](float t) {
		const float a = std::max(0.0f, std::fabs(x + t * root.fx) - hx);
		const float b = std::max(0.0f, std::fabs(z + t * root.fz) - hz);
		return a * a + b * b;
	};
	float gap = std::min(endGap(arm), endGap(-arm));
	for (const float a: {x - hx, x + hx}) {
		for (const float b: {z - hz, z + hz}) {
			if (std::fabs(a * root.fx + b * root.fz) > arm)
				continue;
			const float across = a * root.fz - b * root.fx;
			gap = std::min(gap, across * across);
		}
	}
	return root.hx - rootLength(gap);
}

// Compare a proposed translation at one orientation. A step out or parallel stays available.
template<typename RootLength>
inline bool DeepensFixedContact(RootLength rootLength, ContactBox root, float dx, float dz, float cx, float cz, float hx, float hz) {
	const float old = FixedRootOverlap(rootLength, root, cx, cz, hx, hz);
	root.x += dx;
	root.z += dz;
	return StepPutBack(old, FixedRootOverlap(rootLength, root, cx, cz, hx, hz));
}

// Playtest 32. Require a common clear side for the planning cell and nominal body.
// Both endpoints must also stay within the same corner region.
inline bool OutsideFixedSide(float x, float z, float tx, float tz, float half, float width, float length, float cell) {
	const float nearX = std::min(x, tx), nearZ = std::min(z, tz);
	if (std::min(nearX, nearZ) <= half - 0.5f * cell) // even the planner cell stays short of one edge: a side
		return false;
	const float gap = std::max(nearX, nearZ) - half - BOX_CONTACT_MIN_PEN;
	return gap > 0.0f && 4.0f * gap * gap > std::max(width * width + length * length, 2.0f * cell * cell);
}

// Only the centered A capsule vs the centered Y square has this additional fixed proxy.
// Its segment ends at hz - hx, so every yaw fits within hz. The site's square is clipped
// to its definition disk for this supplementary test only. A single separating axis for
// both endpoints also separates every intervening point. No animation or pose contract.
template<typename RootLength>
inline bool SeparatedProxyCorner(RootLength rootLength, const ContactRoot& mobile, const ContactRoot& site,
		float x, float z, float dx, float dz, float width, float length, float half, float cell) {
	if (mobile.role != ContactRoot::Rigid || site.role != ContactRoot::Site || half != 1.5f * cell ||
			mobile.mins[0] != -mobile.maxs[0] || mobile.mins[2] != -mobile.maxs[2] ||
			!(site.radiusSq >= half * half && site.radiusSq < 2.0f * half * half))
		return false;
	const float sx = x < 0.0f ? -1.0f : 1.0f, sz = z < 0.0f ? -1.0f : 1.0f;
	const float tx = x - dx, tz = z - dz;
	if (!OutsideFixedSide(sx * x, sz * z, sx * tx, sz * tz, half, width, length, cell))
		return false;
	const float distance = rootLength(x * x + z * z);
	if (!(distance > 0.0f))
		return false;
	const float nx = x / distance, nz = z / distance;
	return std::min(nx * x + nz * z, nx * tx + nz * tz) > mobile.maxs[2] + rootLength(site.radiusSq) + BOX_CONTACT_MIN_PEN;
}

// The length of one unit's push in one frame while the pair touches. The original gives the pair one impulse a tick, a velocity
// of max(half the owner's longer side, penetration) + the owner's step (at most its top speed's), split by mass; the owner is
// the unit its pass meets first. framesPerTick spreads that tick over our frames. The cap on the total stays PushCap's.
inline float BoxPushStep(float penetration, float ownerLongSide, float ownerSpeed, float ownerMaxSpeed, float ownMass, float otherMass, float framesPerTick) {
	if (!(penetration >= BOX_CONTACT_MIN_PEN))
		return 0.0f;
	const float half = ownerLongSide * BOX_PUSH_SIZE_SHARE;
	const float base = (penetration > half) ? penetration : half;
	const float step = (ownerSpeed < ownerMaxSpeed) ? ownerSpeed : ownerMaxSpeed;
	const float massSum = ownMass + otherMass;
	const float share = (massSum > 0.0f) ? otherMass / massSum : 0.5f;
	return (base / framesPerTick + step) * share;
}

// How much of a step's push a pair takes at fewer than 30 steps a second (PTH-002-F): as many frames of 30 as part it. At 30 a pair that
// only touches is apart after one frame's push and gets no more; a whole step of 10 threw it three times as far, into the next unit.
// apart: what the whole step's push of both puts between them. 1 at 30.
inline float BoxPushPart(float penetration, float apart, int32_t stepsPerSecond) {
	const int32_t frames = PerStep::InStep(stepsPerSecond);
	int32_t used = 1;
	while (used < frames && apart * static_cast<float>(used) < penetration * static_cast<float>(frames)) ++used;
	return used < frames ? static_cast<float>(used) / static_cast<float>(frames) : 1.0f;
}

// PARITY:lua.nx2 blueprints-units.lua:829-844, Unit.cpp:289-292 a unit's weight in a push: max health x body volume in map units,
// half for hover. The sides are elmos.
inline float BodyWeight(float maxHealth, float wide, float high, float deep, bool hover) {
	constexpr float MU = 8.0f;             // DESIGN: elmos per map unit
	constexpr float HOVER_SHARE = 0.5f;    // PARITY: blueprints-units.lua:829-844
	return maxHealth * (wide / MU) * (high / MU) * (deep / MU) * (hover ? HOVER_SHARE : 1.0f);
}

// Unit vector from the other unit to this one. Coincident centres: along x, opposite for the two (the original picks a random
// way; this is synced).
inline void PushDirection(float dx, float dz, bool higherId, float& outX, float& outZ) {
	const float len = std::sqrt(dx * dx + dz * dz);
	if (len > 0.001f) {
		outX = dx / len;
		outZ = dz / len;
		return;
	}
	outX = higherId ? 1.0f : -1.0f;
	outZ = 0.0f;
}

} // namespace KT1::Core::Move

#endif
