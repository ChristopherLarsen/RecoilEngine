/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: which targets an area blast reaches (HIT-AREA, docs/parity/hit-detection.md in the game repo).
// DS-000092, PARITY: the original tests a target's shape against the blast sphere, but for a blast wider than 3 map
// units it first takes every target whose upright bounding box touches a cube around the blast, 0.707 of the radius to
// each side. The cube's corners stand 1.22 radii out, so a target on the diagonal is hit from outside the sphere.
// Engine-free.

#ifndef KT1_CORE_DAMAGE_BLASTAREA_H
#define KT1_CORE_DAMAGE_BLASTAREA_H

#include <cmath>

namespace KT1::Core::Damage {

inline constexpr float BLAST_CUBE_MIN_RADIUS = 24.0f;   // PARITY: 3 map units of 8 elmos; the radius must be larger
inline constexpr float BLAST_CUBE_HALF = 0.707f;        // PARITY: the cube's half side over the blast radius
inline constexpr float BLAST_CUBE_REACH = 1.2247f;      // DESIGN: the cube's corner over the radius (0.707 * sqrt 3, up)
inline constexpr float BLAST_BOX_REACH = 1.7321f;       // DESIGN: an upright box's corner over its shape's bounding radius

inline bool BlastHasCube(float radius) { return radius > BLAST_CUBE_MIN_RADIUS; }

// how far the target gather has to look, and how much of each target's bounding radius it has to allow for
inline float BlastGatherRadius(float radius) { return BlastHasCube(radius) ? radius * BLAST_CUBE_REACH : radius; }
inline float BlastGatherBounds(float radius) { return BlastHasCube(radius) ? BLAST_BOX_REACH : 1.0f; }

// the upright half size, along one world axis, of a box with half sizes hx hy hz whose own axes have the parts ax ay az
// along that world axis
inline float UprightHalf(float ax, float ay, float az, float hx, float hy, float hz) {
	return std::fabs(ax) * hx + std::fabs(ay) * hy + std::fabs(az) * hz;
}

// whether a blast at pos takes the target with this upright box (centre and half sizes) without the sphere test;
// touching counts
inline bool BlastCubeTouches(const float (&pos)[3], float radius, const float (&centre)[3], const float (&half)[3]) {
	if (!BlastHasCube(radius)) return false;
	const float cube = radius * BLAST_CUBE_HALF;
	for (int i = 0; i < 3; ++i)
		if (std::fabs(centre[i] - pos[i]) > cube + half[i]) return false;
	return true;
}

// DS-000161, PARITY: the original deals an area blast's hits inside the impact call: a target at the rim is hit in the same
// frame as one at the centre, and the shooter still gets the credit. Calls hit(share) at once for a target whose surface is
// `dist` from the blast, or that the cube takes from outside the sphere (then it is at the rim); share is the part of the full
// damage in [0, 1], by the edge effect (1 = the full amount everywhere). Returns whether the target was hit.
template<class Hit>
bool DealBlastHit(float dist, float radius, float edge, bool inCube, Hit&& hit) {
	if (dist > radius) {
		if (!inCube) return false;
		dist = radius;
	}
	// no float work where it is not needed: it can leave a unit alive on 0.0001 health. 0.001 keeps a zero radius finite
	const float share = (edge == 1.0f || dist < 1.0f) ? 1.0f : (radius + 0.001f - dist) / (radius + 0.001f - dist * edge);
	hit(share);
	return true;
}

} // namespace KT1::Core::Damage

#endif
