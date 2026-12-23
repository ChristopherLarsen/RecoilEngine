/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/ShoreSlope.h, engine-free: the slope limit holds under water (DS-000027, MOV-009 v10 R11).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/ShoreSlope.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-DS27-UNDERWATER-SLOPE", "a steep underwater cell blocks amphibious units; hover keeps it only where deep enough over its highest corner") {
	// MOV-009-L: a steep bank wholly under water blocks an amphibious class (v7 let it through)
	KT1_CHECK(!SteepCellPassable(false, -2.0f));
	KT1_CHECK(!SteepCellPassable(false, -6.0f));
	// MOV-009-R: hover crosses where the water over the highest corner is deep enough
	KT1_CHECK(SteepCellPassable(true, -2.0f));
	// MOV-009-S: hover is blocked where the highest corner is shallower than its floating minimum, or dry
	KT1_CHECK(!SteepCellPassable(true, -0.05f));
	KT1_CHECK(!SteepCellPassable(true, -0.7f));   // MO12: 0.1 map units are 0.8 elmos (faf-re sim/STIMap.cpp:3126-3205)
	KT1_CHECK(!SteepCellPassable(true, 1.0f));
	KT1_CHECK(SteepCellPassable(true, -HOVER_MIN_DEPTH));
}
