/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: what a torpedo does when its time to live ends (torpedo-ttl-detonate). Engine-free.
// The original fuzes a projectile in place once its Lifetime runs out: an Air impact, or Underwater when below
// the water, at the position it holds that tick (faf-re Projectile.cpp, lifetime expiry). Stock Recoil instead
// let the torpedo slow and sink until it struck the floor, so it detonated late and somewhere else.

#ifndef KT1_CORE_PROJECTILES_TORPEDOLIFE_H
#define KT1_CORE_PROJECTILES_TORPEDOLIFE_H

#include <algorithm>
#include <cstdint>

namespace KT1::Core::Projectiles {

enum class TorpedoStep { Run, Detonate };

// ttlLeft: the time to live after this step's decrement
inline TorpedoStep TorpedoStepOf(int32_t ttlLeft) {
	return (ttlLeft > 0) ? TorpedoStep::Run : TorpedoStep::Detonate;
}

// a bolt or steered missile (LaserProjectile): its last collision check is at 0; live: it has not hit anything yet
inline bool EndsInPlace(int32_t ttlLeft, bool live, bool noExplode) { return ttlLeft < 0 && live && !noExplode; }

// the life a LaserCannon gives its shot. The stock one ends at the aim point (burnblow, on by default for this type), so a shot
// that misses it stops in the air there. PARITY:faf-re UnitWeapon.cpp:4018-4027: the lifetime is the blueprint's own, or range over
// speed; how far the target stands never counts, and a shot that misses flies on.
inline int32_t LaserLife(int32_t stock, int32_t flightTime) { return std::max(stock, flightTime); }

// PARITY: a torpedo gains its own acceleration up to its top speed (faf-re Projectile.cpp); stock Recoil gave every one 0.2 elmos a
// step. A steered one gets it from the Projectiles rule, so nothing here.
inline float TorpedoSpeed(float speed, bool steered, float accel, float top) {
	return (steered || accel <= 0.0f || speed >= top) ? speed : std::min(top, speed + accel);
}

} // namespace KT1::Core::Projectiles

#endif
