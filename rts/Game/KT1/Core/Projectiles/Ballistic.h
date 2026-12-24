/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: the short-shot launch speed both arcs use (PARITY:BAL-MV): CCannon for its aim, line of fire, lead time and
// launch, ProjectileMath.h for a high shell.

#ifndef KT1_CORE_PROJECTILES_BALLISTIC_H
#define KT1_CORE_PROJECTILES_BALLISTIC_H

#include <cmath>

namespace KT1::Core::Projectiles {

// closer than reduceDist the launch speed v falls with the square root of the distance over it (PARITY:BAL-MV: faf-re
// CAimManipulator.cpp by the horizontal distance, RUnitBlueprint.cpp by the straight one at launch); 0 = no such rule
inline float ShortShotSpeed(float v, float dist, float reduceDist) {
	return reduceDist > dist && dist > 0 ? v * std::sqrt(dist / reduceDist) : v;
}

// a shell whose weapon states no life lives this long, seconds (PARITY: faf-re RProjectileBlueprint.cpp:115, Lifetime 15; Projectile.cpp:441-447).
// It was twice the flight from the barrel as it points at the shot: a high shell is then sent up its own steep arc, and
// burst in the air above its gun when the barrel was still low (film L21727: the T1 mortar, 70 frames after each shot)
constexpr float SHELL_LIFE_S = 15;

// does any arc of speed v under gravity g (negative: down) pass through the point dist away and dy up. A slowed shot can
// fail this up a steep slope inside its range; the original then has no aim and does not fire (PARITY:BAL-ARC)
inline bool ArcReaches(float v, float g, float dist, float dy) {
	const float vsq = v * v;
	return vsq * vsq + 2 * vsq * g * dy - g * g * dist * dist >= 0;
}

// a shell's path as the line of fire test scans it: its height over the muzzle at `dist` along the ground is
// linear * dist + quadratic * dist^2. The steps lie on this parabola, as a shell moves by the mean of its old and new velocity
// (MeanMove.h). flat, up: the launch speed's parts; g: the gravity (negative: down); elmos and steps
struct ShellPath {
	float linear = 0, quadratic = 0;
	float Height(float dist) const { return (linear + quadratic * dist) * dist; }
};
inline ShellPath PathOf(float flat, float up, float g) { return {up / flat, 0.5f * g / (flat * flat)}; }

} // namespace KT1::Core::Projectiles

#endif
