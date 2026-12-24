/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <cmath>

#include "Game/KT1/Core/DrawHost/StepClock.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::DrawHost::StepClock;

KT1_RATE_CASE("DRAWHOST-STEP-CLOCK", "the drawn time runs evenly at the game's speed, whichever drawn frame a step falls in") {
	const float rate = static_cast<float>(testCase.StepsPerSecond());
	for (const float speed : {1.0f, 0.5f, 2.0f}) {
		constexpr float FRAME = 1.0f / 144.0f;   // drawn frames do not divide a step
		StepClock clock;
		int32_t step = 0;
		float last = 0.0f;
		bool even = true;
		for (int32_t frame = 1; frame <= 1440; ++frame) {
			const int32_t due = static_cast<int32_t>(static_cast<float>(frame) * FRAME * rate * speed);
			const float drawn = static_cast<float>(due) + clock.Draw(FRAME, due - step, rate * speed);
			step = due;
			// one frame's worth of steps each time, within the rounding of a clock that adds up
			even = even && (std::abs((drawn - last) - FRAME * rate * speed) < 0.01f);
			last = drawn;
		}
		KT1_CHECK(even);
	}
}

KT1_RATE_CASE("DRAWHOST-STEP-CLOCK-LATE", "a late step is waited for on the last whole step; a pause holds the drawing; a burst does not run ahead") {
	const float rate = static_cast<float>(testCase.StepsPerSecond());
	const float step = 1.0f / rate;
	StepClock clock;
	KT1_CHECK(std::abs(clock.Draw(0.5f * step, 0, rate) - 0.5f) < 1e-4f);
	KT1_CHECK(clock.Draw(0.0f, 0, rate) == clock.part);                    // paused
	KT1_CHECK(clock.Draw(3.0f * step, 0, rate) == 1.0f);                   // late: held, never past
	KT1_CHECK(clock.Draw(0.25f * step, 0, rate) == 1.0f);
	KT1_CHECK(std::abs(clock.Draw(0.25f * step, 1, rate) - 0.25f) < 1e-4f); // goes on from the held step, no jump
	KT1_CHECK(clock.Draw(0.25f * step, 4, rate) == 0.0f);                  // four steps at once
	KT1_CHECK(clock.Draw(0.25f * step, -5, rate) == 0.25f);                // a loaded game counts back
}
