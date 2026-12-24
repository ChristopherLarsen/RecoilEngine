/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <cmath>

#include "Game/KT1/Core/MatchGuard/StepQueue.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::StepQueue;

KT1_CASE("NET-QUEUE-30", "at 30 steps a second the queue rule is the engine's own, to the bit") {
	bool same = true;
	for (const float speed : {0.1f, 0.5f, 1.0f, 1.7f, 10.0f}) {
		int old = -1;
		float now = -1.0f;
		for (const uint32_t queued : {0u, 3u, 9u, 10u, 11u, 40u, 41u, 300u, 300u, 12u, 25u, 2u, 0u, 1u, 12u}) {
			const float mixed = old * 1.0f + (queued * 1.0f - old * 1.0f) * 0.1f;
			old = (queued < static_cast<uint32_t>(old)) ? static_cast<int>(queued) : static_cast<int>(mixed);
			now = Smooth(now, queued, 30);
			same = same && now == static_cast<float>(old) && RunRate(speed, now, 30) == 30 * speed + old - (2 * speed);
		}
	}
	KT1_CHECK(same);
}

KT1_CASE("NET-QUEUE-KEPT", "the steps kept waiting are about the same time, never none") {
	KT1_CHECK(Kept(30) == 2 && Kept(20) == 1 && Kept(10) == 1 && Kept(60) == 4);
}

KT1_RATE_CASE("NET-QUEUE-CATCH-UP", "catching up starts at the same backlog in seconds, a third of one, and then clears it") {
	const int32_t rate = testCase.StepsPerSecond();
	const float kept = static_cast<float>(Kept(rate));
	const auto settled = [rate](float seconds) {
		float smooth = 0.0f;
		for (int32_t reading = 0; reading < 200; ++reading)
			smooth = Smooth(smooth, static_cast<uint32_t>(std::lround(seconds * static_cast<float>(rate))), rate);
		return smooth / static_cast<float>(rate);
	};
	KT1_CHECK(settled(0.3f) == 0.0f);
	KT1_CHECK(settled(0.4f) > 0.0f);
	// two seconds waiting: over a second and a half of it is seen, and the machine runs that much faster
	const float seen = settled(2.0f);
	KT1_CHECK(seen > 1.6f && seen < 1.8f);
	KT1_CHECK(RunRate(1.0f, seen * static_cast<float>(rate), rate) > 2.0f * static_cast<float>(rate));
	// with just the kept steps waiting it runs at the game's speed
	KT1_CHECK(RunRate(1.0f, kept, rate) == static_cast<float>(rate));
	KT1_CHECK(Smooth(5.0f, 2, rate) == 2.0f);   // a shorter queue counts at once
}
