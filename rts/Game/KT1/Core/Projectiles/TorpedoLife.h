/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: what a torpedo does when its time to live ends (torpedo-ttl-detonate). Engine-free.
// The original fuzes a projectile in place once its Lifetime runs out: an Air impact, or Underwater when below
// the water, at the position it holds that tick (faf-re Projectile.cpp, lifetime expiry). Stock Recoil instead
// let the torpedo slow and sink until it struck the floor, so it detonated late and somewhere else.

#ifndef KT1_CORE_PROJECTILES_TORPEDOLIFE_H
#define KT1_CORE_PROJECTILES_TORPEDOLIFE_H

#include <cstdint>

namespace KT1::Core::Projectiles {

enum class TorpedoStep { Run, Detonate };

// ttlLeft: the time to live after this step's decrement
inline TorpedoStep TorpedoStepOf(int32_t ttlLeft) {
	return (ttlLeft > 0) ? TorpedoStep::Run : TorpedoStep::Detonate;
}

// a bolt or steered missile (LaserProjectile): its last collision check is at 0; live: it has not hit anything yet
inline bool EndsInPlace(int32_t ttlLeft, bool live, bool noExplode) { return ttlLeft < 0 && live && !noExplode; }

// the life a LaserCannon gives its shot: the stock one covers its range in a straight line; its def's flight time can be longer
inline int32_t LaserLife(int32_t stock, int32_t flightTime, bool selfExplode) {
	return (selfExplode || flightTime <= stock) ? stock : flightTime;
}

} // namespace KT1::Core::Projectiles

#endif
