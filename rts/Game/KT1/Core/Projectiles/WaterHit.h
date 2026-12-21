/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: WaterHit - which water hit an effect layer shows: open water, or something struck at or under the waterline.
//   An effect layer's surface flags are joined by "or", so "on water with nothing struck" needs a flag of its own: with "water" and
//   "nounit" a layer also shows on every land miss. Graphics only.

#ifndef KT1_CORE_PROJECTILES_WATER_HIT_H
#define KT1_CORE_PROJECTILES_WATER_HIT_H

namespace KT1::Core::Projectiles {

struct WaterHit {
	bool open = false;               // the surface, nothing struck: the look's splash
	bool struck = false;             // the surface, a unit, wreck or shield struck: the look's land set
	bool underOpen = false;          // the same two under the water
	bool underStruck = false;
};

// onSurface and under: the surface the engine gives the explosion's height; both false over land, in the air and on void water
constexpr WaterHit WaterHitOf(bool onSurface, bool under, bool hitSomething) {
	return {onSurface && !hitSomething, onSurface && hitSomething, under && !hitSomething, under && hitSomething};
}

} // namespace KT1::Core::Projectiles

#endif
