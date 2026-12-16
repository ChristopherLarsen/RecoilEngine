/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move SubSpeed: the submerged speed change (03-121).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/SubSpeed.h"
#include "Game/KT1/Core/SubDive/DiveState.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-SUBSPEED-END", "03-121 the first frame on the submerged layer already has the submerged speed") {
	using KT1::Core::SubDive::Timing;
	KT1_CHECK_EQ(SubSpeedFactor(!Timing(29, 30.0f).changing, 0.62f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(!Timing(30, 30.0f).changing, 0.62f), 0.62f);
}

KT1_CASE("MOVE-SUBSPEED", "submerged and settled: the def multiplier; surfaced or still moving: 1; a zero or negative multiplier clamps to 0.01") {
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.92f), 0.92f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.62f), 0.62f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 1.0f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(false, 0.92f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(false, 0.0f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.0f), 0.01f);
	KT1_CHECK_EQ(SubSpeedFactor(true, -0.5f), 0.01f);
}
