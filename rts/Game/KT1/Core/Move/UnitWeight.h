/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: unit weight (03-059, PTH-002 v8). No engine include: tested engine-free (Test/Move).
// A unit's density comes from its health, scaled up a little; a hover unit counts lighter, but
// only inside the health branch: a health-less unit keeps the fallback density unscaled. The
// collision mass is density times the three sizes; the push split in the mover reads the result
// off the def through each unit.

#ifndef KT1_CORE_MOVE_UNITWEIGHT_H
#define KT1_CORE_MOVE_UNITWEIGHT_H

namespace KT1::Core::Move {

inline constexpr float NO_HEALTH_DENSITY = 10.5f;    // DESIGN: the fallback density of a unit with no health
inline constexpr float HEALTH_DENSITY_SCALE = 1.05f; // DESIGN: health turned into density
inline constexpr float HOVER_DENSITY_SCALE = 0.52f;  // DESIGN: hover counted lighter, inside the health branch only

// the density: the health, scaled (and hover-scaled), or the fallback when there is no health
inline float Density(bool hasHealth, float health, bool hover) {
	if (!hasHealth)
		return NO_HEALTH_DENSITY;
	float density = health * HEALTH_DENSITY_SCALE;
	if (hover)
		density *= HOVER_DENSITY_SCALE;
	return density;
}

// the collision mass: density times the sizes on the three axes
inline float CollisionMass(float density, float sizeX, float sizeY, float sizeZ) {
	return density * sizeX * sizeY * sizeZ;
}

} // namespace KT1::Core::Move

#endif
