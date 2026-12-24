/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Common/DisplayBeat.h"
#include "Game/KT1/Core/Common/Rate.h"

#include <cmath>

using namespace KT1::Core;

KT1_RATE_CASE("COMMON-DISPLAY-BEAT", "SIM-10HZ: the sound thread, the first-person follow, the wait orders and the start camera keep their time at any sim rate") {
	const int32_t rate = testCase.StepsPerSecond();
	KT1_CHECK(DISPLAY_BEAT_MS == 33 && DISPLAY_BEAT_S == 1.0f / 30);   // KT1 lint: allow frame-literal the old values
	KT1_CHECK_EQ(DisplaySteps(0.37f, 30), 0.37f);                      // KT1 lint: allow frame-literal untouched at 30
	// a second of the follow's easing (0.95 a step at 30), drawn in halves of a step
	float left = 1.0f;
	for (int32_t i = 0; i < 2 * rate; ++i) left *= std::pow(0.95f, DisplaySteps(0.5f, rate));
	KT1_CHECK(std::fabs(left - std::pow(0.95f, 30.0f)) < 1e-4f);       // KT1 lint: allow frame-literal 30 steps a second
	KT1_CHECK_EQ(Rate::Of30(3, rate) * 10, rate);                      // the wait orders' look, every 0.1 s
	KT1_CHECK_EQ(Rate::Steps(3.0f), 3 * rate);                         // the start camera gives up
	KT1_CHECK_EQ(Rate::Of30(5), rate == 30 ? 5 : 2);                   // KT1 lint: allow frame-literal and holds, 5 steps at 30
}
