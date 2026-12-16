/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/TerrainStack/TerrainStack.h FidelityTier, engine-free (20-070).

#include "../KT1Test.h"
#include "Map/SMF/ROAM/RoamLod.h"

#include "Game/KT1/Draw/TerrainStack/TerrainStack.h"

using namespace KT1::TerrainStack;

KT1_CASE("TERRAIN-ROAM-DISTANCE", "a zoom jump into the close band refines once, including at the patch centre") {
	KT1_CHECK_EQ(RoamLod::DistanceRatio(2000.0f, 100.0f), 4.0f);
	KT1_CHECK_EQ(RoamLod::DistanceRatio(500.0f, 0.0f), 1.0f);
	KT1_CHECK_EQ(RoamLod::DistanceRatio(0.0f, 0.0f), 1.0f);
	KT1_CHECK_EQ(RoamLod::DistanceRatio(100.0f, 2000.0f), 0.25f);
}

KT1_CASE("TERRAIN-FIDELITY-LEVELS", "the option's low / medium / high GroundDetail pick shader paths 2 / 1 / 0") {
	KT1_CHECK_EQ(FidelityTier(30), 2);
	KT1_CHECK_EQ(FidelityTier(60), 1);
	KT1_CHECK_EQ(FidelityTier(120), 0);
}

KT1_CASE("TERRAIN-FIDELITY-BOUNDS", "values between and beyond the options fall to the nearest lower level") {
	KT1_CHECK_EQ(FidelityTier(0), 2);
	KT1_CHECK_EQ(FidelityTier(-5), 2);
	KT1_CHECK_EQ(FidelityTier(59), 2);
	KT1_CHECK_EQ(FidelityTier(119), 1);
	KT1_CHECK_EQ(FidelityTier(200), 0);
}
