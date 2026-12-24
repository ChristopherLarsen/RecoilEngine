/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 Projectiles: a large glow is not cut by the ground it lights (combat films, 2026-12-24, L21840).
//
// A sprite faces the camera, so with the camera tilted its lower half is under the ground and the depth test cuts it along a
// straight line. The original lays the lights of its blasts flat on the ground (effects.nx2 effects/particle.fx, inFlat), where
// nothing cuts them. Here each corner of such a sprite moves towards the eye along its own line of sight, by the sprite's size:
// its place on the screen stays the same to the pixel, only its depth is nearer.

#ifndef KT1_CORE_PROJECTILES_GLOW_NEARER_H
#define KT1_CORE_PROJECTILES_GLOW_NEARER_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Projectiles {

constexpr float GLOW_SIZE = 16.0f;        // DESIGN: elmos, half the sprite's width: smaller ones have the pass's own pull of 2 elmos
constexpr int GLOW_COVER = 3;             // DESIGN: a glow adds light: its cover is at most a third of its light
constexpr float GLOW_NEAREST = 0.5f;      // DESIGN: never nearer than half the way to the eye

// colour: red, green, blue, cover, as the colour map gives them (light already multiplied in)
inline bool IsLargeGlow(float size, const uint8_t* colour) {
	return size >= GLOW_SIZE && colour[3] * GLOW_COVER <= std::max({colour[0], colour[1], colour[2]});
}

// the share of the way to the eye a corner at this distance moves
inline float NearerShare(float size, float distance) {
	return distance > 0.0f ? std::min(size / distance, GLOW_NEAREST) : 0.0f;
}

template<typename Vec> Vec Nearer(const Vec& corner, const Vec& eye, float size) {
	const float dx = eye.x - corner.x, dy = eye.y - corner.y, dz = eye.z - corner.z;
	const float k = NearerShare(size, std::sqrt(dx * dx + dy * dy + dz * dz));
	return Vec(corner.x + dx * k, corner.y + dy * k, corner.z + dz * k);
}

} // namespace KT1::Core::Projectiles

#endif
