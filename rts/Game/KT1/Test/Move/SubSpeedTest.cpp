/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move SubSpeed: the submerged speed change (03-121).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/SubSpeed.h"
#include "Game/KT1/Core/SubDive/DiveState.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-SUBSPEED-END", "03-121 speed changes on Down and returns on Top") {
	using namespace KT1::Core::SubDive;
	KT1_CHECK_EQ(SubSpeedFactor(BelowSurface(true, Timing(0, 30.0f).changing), 0.9f), 0.9f);
	KT1_CHECK_EQ(SubSpeedFactor(BelowSurface(true, Timing(30, 30.0f).changing), 0.9f), 0.9f);
	KT1_CHECK_EQ(SubSpeedFactor(BelowSurface(false, Timing(29, 30.0f).changing), 0.6f), 0.6f);
	KT1_CHECK_EQ(SubSpeedFactor(BelowSurface(false, Timing(30, 30.0f).changing), 0.6f), 1.0f);
}

KT1_CASE("MOVE-SUBSPEED", "diving or submerged: the def multiplier; fully surfaced: 1; a zero or negative multiplier clamps to 0.01") {
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.92f), 0.92f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.62f), 0.62f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 1.0f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(false, 0.92f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(false, 0.0f), 1.0f);
	KT1_CHECK_EQ(SubSpeedFactor(true, 0.0f), 0.01f);
	KT1_CHECK_EQ(SubSpeedFactor(true, -0.5f), 0.01f);
}
