/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: WaterHit - which water hit an effect layer shows: open water, or something struck at or under the waterline;
//   and where a layer starts: at the hit, at the water's level, or on the ground below.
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

// how deep a hit is, in elmos; 0 where it met no water
constexpr float HitDepth(bool inWater, float y, float waterLevel) { return (inWater && y < waterLevel) ? waterLevel - y : 0.0f; }

// a layer's "maxDepth": it is not made by a deeper hit; 0 or less: made at every depth
constexpr bool ShownAtDepth(float depth, float maxDepth) { return !(maxDepth > 0.0f && depth > maxDepth); }

// a layer's "atSurface": a hit below the water starts it at the water's level. PARITY: the original's SnapToWaterline, which
// lifts an emission from below only.
constexpr float LayerHeight(bool atSurface, float depth, float y) { return atSurface ? y + depth : y; }

// a layer's "atGround": it starts on the ground below the effect, and is not made where that ground lies under water (dust under a
// gun's muzzle); its "maxHeight": it is not made by an effect higher than that over the ground, 0 or less: at every height. DESIGN:
// the original has neither.
constexpr bool ShownOverGround(bool atGround, float maxHeight, float y, float ground, float waterLevel) {
	return !(atGround && ground < waterLevel) && !(maxHeight > 0.0f && y - ground > maxHeight);
}
constexpr float GroundLayerHeight(bool atGround, float ground, float y) { return atGround ? ground : y; }

} // namespace KT1::Core::Projectiles

#endif
