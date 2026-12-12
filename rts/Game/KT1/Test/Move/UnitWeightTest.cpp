/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move UnitWeight: the health density and the collision mass (03-059, PTH-002 v8).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/UnitWeight.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-WEIGHT-LAND", "land: density is the health scaled up, and the mass is the density times the three sizes") {
	KT1_CHECK_EQ(Density(true, 1000.0f, false), 1050.0f);
	KT1_CHECK_EQ(CollisionMass(1050.0f, 2.0f, 1.5f, 3.0f), 9450.0f);
}

KT1_CASE("MOVE-WEIGHT-HOVER", "hover with health: density is the land density scaled down, at equal health and size") {
	KT1_CHECK_EQ(Density(true, 1000.0f, true), 546.0f);
	KT1_CHECK(CollisionMass(Density(true, 1000.0f, true), 2.0f, 1.5f, 3.0f) < CollisionMass(Density(true, 1000.0f, false), 2.0f, 1.5f, 3.0f));
}

KT1_CASE("MOVE-WEIGHT-NOHEALTH", "no health: the fallback density, unscaled by hover; health-2000 land outweighs health-1000 hover at equal size") {
	KT1_CHECK_EQ(Density(false, 0.0f, true), 10.5f);
	KT1_CHECK_EQ(Density(false, 0.0f, false), 10.5f);
	KT1_CHECK(CollisionMass(Density(true, 2000.0f, false), 2.0f, 1.5f, 3.0f) > CollisionMass(Density(true, 1000.0f, true), 2.0f, 1.5f, 3.0f));
}
