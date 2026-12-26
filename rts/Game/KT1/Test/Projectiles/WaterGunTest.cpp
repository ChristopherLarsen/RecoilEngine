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

KT1_CASE("PROJ-WATER-GUN-CMD", "PARITY: the original 2026-12-26, runs 20261226-112149 and -112932: the four commanders' guns by depth, 8 elmos to a map unit") {
	using KT1::Core::Projectiles::GunUnderWater;
	const float height[4] = {10.9f, 13.1f, 11.0f, 12.9f};       // UEL0001, URL0001, UAL0001, XSL0001: 1.36, 1.64, 1.37 and 1.61 over the feet
	const float muzzle[4] = {9.7f, 16.5f, 12.6f, 8.1f};         // our models' muzzles over the feet
	const struct { float deep; bool fires[4]; } rows[] = {
		{-0.5f, {true, true, true, true}}, {1.1f, {true, true, true, true}}, {1.35f, {true, true, true, true}},
		{1.42f, {false, true, false, true}}, {1.6f, {false, true, false, true}}, {2.5f, {false, false, false, false}},
	};
	for (const auto& r : rows) {
		for (int i = 0; i < 4; ++i) {
			const float feet = -8.0f * r.deep;
			KT1_CHECK(GunUnderWater(feet + muzzle[i], feet, height[i]) == !r.fires[i]);
		}
	}
}

KT1_CASE("PROJ-WATER-GUN-START", "MO7b: a bolt starts at the stated height where the model's muzzle is under water and the original's is not") {
	using KT1::Core::Projectiles::ShotHeight;
	KT1_CHECK(ShotHeight(-0.9f, -8.8f, 12.9f) == -8.8f + 12.9f);   // XSL0001 at 1.1 deep: ours 0.9 under, the original's 4.1 over
	KT1_CHECK(ShotHeight(0.7f, -8.8f, 10.9f) == 0.7f);             // our muzzle is dry: the shot leaves the model's
	KT1_CHECK(ShotHeight(-9.7f, -20.0f, 10.9f) == -9.7f);          // the original's is under too: no lift
	KT1_CHECK(ShotHeight(-0.9f, -8.8f, 0.0f) == -0.9f);            // nothing stated
}
