/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/DrawHost/WaveClock.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::DrawHost::WaveClock;

KT1_RATE_CASE("DRAWHOST-WAVE-CLOCK", "the waves run evenly at the game's speed, whichever picture a step falls in") {
	const float rate = static_cast<float>(testCase.StepsPerSecond());
	for (const float speed : {1.0f, 0.5f, 2.0f}) {
		constexpr float FRAME = 1.0f / 25.0f;   // fewer pictures than steps: one or two steps each
		WaveClock clock;
		double last = clock.Draw(0.0, 0.0f, rate, speed);
		bool even = true;
		for (int32_t frame = 1; frame <= 1000; ++frame) {
			const double game = std::floor(frame * FRAME * rate * speed);   // the step alone, no way to the next
			const double drawn = clock.Draw(game, FRAME, rate, speed);
			even = even && std::abs((drawn - last) / (FRAME * rate * speed) - 1.0) < 0.2;
			last = drawn;
		}
		KT1_CHECK(even);
		KT1_CHECK(std::abs(last - 40.0 * rate * speed) < 1.5);   // DESIGN: 1000 pictures are 40 seconds; no drift
	}
}

KT1_RATE_CASE("DRAWHOST-WAVE-CLOCK-HOLD", "a held step and the burst after it neither stop the waves dead, turn them back nor make them leap") {
	const float rate = static_cast<float>(testCase.StepsPerSecond());
	constexpr float FRAME = 1.0f / 50.0f;
	WaveClock clock;
	double game = 0.0, last = clock.Draw(0.0, 0.0f, rate, 1.0f);
	double least = 1.0, most = 0.0;
	for (int32_t frame = 1; frame <= 500; ++frame) {
		const double real = frame * FRAME * rate;
		if (frame <= 100 || frame > 125) game = real;   // half a second without a step, then all of them at once
		const double drawn = clock.Draw(game, FRAME, rate, 1.0f);
		const double share = (drawn - last) / (FRAME * rate);
		least = std::min(least, share);
		most = std::max(most, share);
		last = drawn;
	}
	KT1_CHECK(least > 0.5);
	KT1_CHECK(most < 1.5);
	KT1_CHECK(std::abs(last - game) < 0.1 * rate);
}

KT1_RATE_CASE("DRAWHOST-WAVE-CLOCK-STAND", "a pause holds the waves; a game that waits brings them to rest; a loaded or skipped game sets them at once") {
	const float rate = static_cast<float>(testCase.StepsPerSecond());
	WaveClock clock;
	KT1_CHECK(clock.Draw(10.0 * rate, 0.0f, rate, 1.0f) == 10.0 * rate);
	const double before = clock.Draw(10.0 * rate, 0.1f, rate, 1.0f);
	for (int32_t i = 0; i < 100; ++i) KT1_CHECK(clock.Draw(10.0 * rate, 0.0f, rate, 1.0f) == before);   // paused
	for (int32_t i = 0; i < 1000; ++i) {
		const double last = clock.time;
		KT1_CHECK(clock.Draw(10.0 * rate, 0.02f, rate, 1.0f) >= last);
	}
	KT1_CHECK(clock.time <= 11.01 * rate);   // a second further, no more
	KT1_CHECK(clock.Draw(100.0 * rate, 0.02f, rate, 1.0f) == 100.0 * rate);   // skipped on
	KT1_CHECK(clock.Draw(3.0 * rate, 0.02f, rate, 1.0f) == 3.0 * rate);       // loaded back
}
