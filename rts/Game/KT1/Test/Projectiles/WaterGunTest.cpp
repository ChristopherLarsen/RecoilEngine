/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 gun-under-water cases (MO7b), worked by hand: the giant's head gun is 53.5 elmos up in the original, 6.2 in our model.

#include "Game/KT1/Core/Projectiles/WaterGun.h"
#include "Game/KT1/Test/KT1Test.h"

KT1_CASE("PROJ-WATER-GUN", "PARITY:faf-re UnitWeapon.cpp:3099-3110: the water test reads the stated muzzle height where there is one") {
	using KT1::Core::Projectiles::GunUnderWater;
	KT1_CHECK(GunUnderWater(-25.8f, -32.0f, 0.0f));     // 4 map units deep, nothing stated: the model's muzzle is under
	KT1_CHECK(!GunUnderWater(-25.8f, -32.0f, 53.5f));   // the original's head is 21.5 above the water
	KT1_CHECK(GunUnderWater(-53.8f, -60.0f, 53.5f));    // deeper than the head
	KT1_CHECK(!GunUnderWater(6.2f, 0.0f, 53.5f) && !GunUnderWater(6.2f, 0.0f, 0.0f));   // dry land
	KT1_CHECK(GunUnderWater(0.0f, -6.2f, 0.0f));        // at the surface counts as under, as before
}
