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

// CO12, PARITY:faf-re unit/core/UnitWeapon.cpp:281-358: an aircraft lets its torpedoes go as any gun fires: the target within the weapon's own range
// of the aircraft on the ground plan, past its least range, and no further aside of the nose than the heading arc. The way they fall is not counted:
// that is the bombs' rule (NeedToComputeBombDrop), which no torpedo bomber states. The stock engine added the fall and half the salvo to the range.
// toX, toZ: aircraft to target; noseX, noseZ: its heading, any length; cosArc: of the heading arc
inline bool AirTorpedoInReach(float toX, float toZ, float noseX, float noseZ, float rangeMax, float rangeMin, float cosArc) {
	const float distSq = toX * toX + toZ * toZ, noseSq = noseX * noseX + noseZ * noseZ;
	if (distSq > rangeMax * rangeMax || distSq <= rangeMin * rangeMin || noseSq <= 0.0f) return false;
	// dot >= cosArc * |to| * |nose|, without a root
	const float dot = toX * noseX + toZ * noseZ, edge = cosArc * cosArc * distSq * noseSq;
	return cosArc >= 0.0f ? (dot >= 0.0f && dot * dot >= edge) : (dot >= 0.0f || dot * dot <= edge);
}

} // namespace KT1::Core::Projectiles

#endif
