/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: is a gun that needs air under water (MO7b). Engine-free; heights in elmos, water at 0.

#ifndef KT1_CORE_PROJECTILES_WATERGUN_H
#define KT1_CORE_PROJECTILES_WATERGUN_H

namespace KT1::Core::Projectiles {

// PARITY:faf-re UnitWeapon.cpp:3099-3110, 2803-2816: the original tests the muzzle bone. A weapon of a unit whose model is far
// lower than the original's states that bone's height (customParams.water_gun_height), taken from the unit's feet, and the test
// reads it instead of the model's muzzle. 0: none stated. A beam still leaves the
// model's muzzle; a bolt starts where ShotHeight says.
inline bool GunUnderWater(float muzzleY, float unitY, float statedHeight) {
	return (statedHeight > 0.0f ? unitY + statedHeight : muzzleY) <= 0.0f;
}

// Where a bolt starts: a model's muzzle under water, where the original's stands above it, is lifted to the original's height, or
// the bolt ends in the water it starts in. A muzzle above the water, or a gun that is under it, keeps the model's.
inline float ShotHeight(float muzzleY, float unitY, float statedHeight) {
	return (muzzleY <= 0.0f && statedHeight > 0.0f && !GunUnderWater(muzzleY, unitY, statedHeight)) ? unitY + statedHeight : muzzleY;
}

} // namespace KT1::Core::Projectiles

#endif
