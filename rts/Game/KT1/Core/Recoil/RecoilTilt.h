/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the recoil hull tilt (03-068), engine-free and tested in Test/Recoil. The original does not push a unit
// backwards: an impulse's part along the unit's forward direction is thrown away, and the sideways/up remainder,
// scaled by the blend, feeds a stored recoil vector. Each motion step (the vertical part of both vectors is zero,
// which the 2D state below has by construction) the recoil vector is damped, added to the tilt offset, and pulled
// back by the tilt offset times the stability. The hull up-direction is (0,1,0) plus the tilt offset, normalised,
// so the hull wobbles and settles level; there is no position push. Our values: blend 0.105, damping 0.52
// (retention 0.48 per step), stability 0.21; the projection and spring rules are the original's.

#ifndef KT1_CORE_RECOIL_RECOIL_TILT_H
#define KT1_CORE_RECOIL_RECOIL_TILT_H

namespace KT1::Core::Recoil {

inline constexpr float BLEND = 0.105f;
inline constexpr float DAMPING = 0.52f;
inline constexpr float STABILITY = 0.21f;

// the wobble state, x/z only (the y parts are the ones each step zeroes)
struct Tilt {
#if defined(USING_CREG)
	// engine builds only (SupComGroundMoveType.h includes this after creg): creg like float3, bound in
	// SupComGroundMoveType.cpp. Engine-free tests see the plain struct; this header includes nothing.
	CR_DECLARE_STRUCT(Tilt)
#endif
	float rx = 0, rz = 0;   // tilt offset: added to the hull up-direction
	float vx = 0, vz = 0;   // recoil vector: receives impulses, feeds the tilt offset each step
};

// adds an impulse in world axes to the recoil vector: the part along the forward direction (any non-zero length;
// the caller passes the unit's forward) is removed, the remainder scaled by blend is added. The remainder's y is
// dropped: the next Step zeroes the vertical part before it can move the tilt offset, so it is never kept.
inline void Add(Tilt& t, float ix, float iy, float iz, float fx, float fy, float fz, float blend) {
	float remX = ix, remZ = iz;
	const float len2 = fx * fx + fy * fy + fz * fz;
	if (len2 > 0.0f) {
		const float along = (ix * fx + iy * fy + iz * fz) / len2;
		remX -= fx * along;
		remZ -= fz * along;
	}
	t.vx += remX * blend;
	t.vz += remZ * blend;
}

// one motion step: damp the recoil vector, add it to the tilt offset, then spring back by the updated offset
inline void Step(Tilt& t, float damping, float stability) {
	const float keep = 1.0f - damping;
	t.vx *= keep;
	t.vz *= keep;
	t.rx += t.vx;
	t.rz += t.vz;
	t.vx -= t.rx * stability;
	t.vz -= t.rz * stability;
}

} // namespace KT1::Core::Recoil

#endif
