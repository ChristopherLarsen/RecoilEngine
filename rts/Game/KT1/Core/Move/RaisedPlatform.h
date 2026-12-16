/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: raised platforms (03-056). No engine include: tested engine-free (Test/Move).
// A def may carry flat quads (12 floats each: 4 vertices as (x,z,y) local elmos, unrotated) that
// ground units stand and drive on: the first quad whose x/z bounds (vertex0..vertex3) contain the
// point lifts it by bilinear interpolation (z blend 0->2, then x blend 0->1); outside gives 0.
// The candidate pick keeps the nearest centre by dx*dx+dy*dy+dz*dz among immobile, alive owners
// whose def has quads. Our values: a quad narrower than RAISED_PLATFORM_MIN_SPAN either way is
// skipped (the original divides unguarded); there is no point-in-quad test at pick time.

#ifndef KT1_CORE_MOVE_RAISEDPLATFORM_H
#define KT1_CORE_MOVE_RAISEDPLATFORM_H

#include <algorithm>
#include <cmath>

namespace KT1::Core::Move {

inline constexpr float RAISED_PLATFORM_MIN_SPAN = 0.011f;   // DESIGN: the smallest quad span (elmos) that still lifts

// the lift (elmos) of world point (x,z) over the ground under quads[0..n) owned at (ox,oz), or 0
inline float Lift(const float* quads, int n, float ox, float oz, float x, float z, int facing = 0) {
	// Convert world coordinates back to the model's unrotated +Z exit.
	// Build facings are south, east, north, west, in quarter turns.
	const float dx = x - ox, dz = z - oz;
	const float lx = (facing == 1 ? -dz : facing == 2 ? -dx : facing == 3 ? dz : dx);
	const float lz = (facing == 1 ? dx : facing == 2 ? -dz : facing == 3 ? -dx : dz);
	for (int b = 0; b + 11 < n; b += 12) {
		const float x0 = quads[b + 0], z0 = quads[b + 1], y0 = quads[b + 2];
		const float x1 = quads[b + 3], y1 = quads[b + 5];
		const float z2 = quads[b + 7], y2 = quads[b + 8];
		const float x3 = quads[b + 9], z3 = quads[b + 10], y3 = quads[b + 11];
		if (lx < x0 || lx > x3 || lz < z0 || lz > z3)
			continue;
		const float spanX = x1 - x0;
		const float spanZ = z2 - z0;
		if (std::fabs(spanX) < RAISED_PLATFORM_MIN_SPAN || std::fabs(spanZ) < RAISED_PLATFORM_MIN_SPAN)
			continue;
		const float zBlend = (lz - z0) / spanZ;
		const float yOnLeft = y0 + (y2 - y0) * zBlend;
		const float yOnRight = y1 + (y3 - y1) * zBlend;
		const float xBlend = (lx - x0) / spanX;
		return yOnLeft + (yOnRight - yOnLeft) * xBlend;
	}
	return 0.0f;
}

// 03-056: SolidObject tests height against bare ground (or water for a hover).
// Deck height belongs to the deliberate lift along with footprint and hover offsets.
inline float ContactLift(float snapped, float ground, bool hover) {
	return std::max(0.0f, snapped - (hover ? std::max(ground, 0.0f) : ground));
}

// one platform candidate: its centre offset from the mover (dx,dy,dz) and whether it may be picked
struct Cand {
	float dx = 0.0f, dy = 0.0f, dz = 0.0f;   // candidate centre minus mover centre (elmos)
	bool mobile = false;                    // mobile owners never carry a deck
	bool dead = false;                      // dead owners give no lift
	bool hasQuads = false;                  // the def list is non-empty
};

// the index of the nearest candidate that may be picked, or -1
inline int Pick(const Cand* cands, int n) {
	int best = -1;
	float bestSq = 0.0f;
	for (int i = 0; i < n; ++i) {
		if (cands[i].mobile || cands[i].dead || !cands[i].hasQuads)
			continue;
		const float d = cands[i].dx * cands[i].dx + cands[i].dy * cands[i].dy + cands[i].dz * cands[i].dz;
		if (best < 0 || d < bestSq) {
			best = i;
			bestSq = d;
		}
	}
	return best;
}

} // namespace KT1::Core::Move

#endif
