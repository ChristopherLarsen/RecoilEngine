/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: one small effect played many times on a circle (fx-gaps-1227).

#include <cmath>

#include "Game/KT1/Core/Projectiles/RepeatPlan.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Projectiles;

namespace {

// PARITY: AIFQuantumWarhead02: 50 flares over 5 s, 32 elmos out, any angle
RepeatPlan Flares(uint32_t seed) { return {50, 150, 32.0f, 0.5f, 1.0f, seed}; }

bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

} // namespace

KT1_CASE("REPEAT-TIME", "every copy is made once, in its time, however the frames fall") {
	for (uint32_t seed = 0; seed < 20; ++seed) {
		const RepeatPlan p = Flares(seed);
		int32_t made = 0, last = 0;
		for (int32_t age = 0; !RepeatOver(p, made, age, 30); ++age) {
			const int32_t due = RepeatsDue(p, made, age);
			KT1_CHECK(due >= 0 && due <= 2);              // gaps of 1.5 to 4.5 frames
			if (due > 0) last = age;
			made += due;
		}
		KT1_CHECK_EQ(made, 50);
		KT1_CHECK(last >= 145 && last <= 150);
		for (int32_t i = 1; i < 50; ++i) {
			const float gap = RepeatDue(p, i) - RepeatDue(p, i - 1);
			KT1_CHECK((i == 1 || gap > 1.499f) && gap < 4.501f);
		}
	}
}

KT1_CASE("REPEAT-EVEN", "without a random share the steps and the angles are even, and the seed does not matter") {
	RepeatPlan p = {4, 40, 10.0f, 0.0f, 0.0f, 7};
	for (int32_t i = 0; i < 4; ++i)
		KT1_CHECK(Near(RepeatDue(p, i), i * 10.0f));
	const RepeatCopy a = RepeatCopyOf(p, 0), b = RepeatCopyOf(p, 1), c = RepeatCopyOf(p, 2);
	KT1_CHECK(Near(a.x, 0.0f) && Near(a.z, 10.0f));
	KT1_CHECK(Near(b.x, 10.0f) && Near(b.z, 0.0f));
	KT1_CHECK(Near(c.x, 0.0f) && Near(c.z, -10.0f));
	p.seed = 8;
	KT1_CHECK(RepeatCopyOf(p, 1).x == b.x && RepeatCopyOf(p, 1).z == b.z);
}

KT1_CASE("REPEAT-CIRCLE", "each copy stands on the circle and points outward and up; the angles go all the way round") {
	int32_t quarter[4] = {};
	for (uint32_t seed = 0; seed < 20; ++seed) {
		const RepeatPlan p = Flares(seed);
		for (int32_t i = 0; i < 50; ++i) {
			const RepeatCopy c = RepeatCopyOf(p, i);
			KT1_CHECK(c.turned && std::fabs(std::sqrt(c.x * c.x + c.z * c.z) - 32.0f) < 0.01f);
			KT1_CHECK(Near(c.dirX * c.dirX + c.dirY * c.dirY + c.dirZ * c.dirZ, 1.0f));
			KT1_CHECK(Near(c.dirY, 0.4472136f) && c.dirX * c.x + c.dirZ * c.z > 28.0f);
			++quarter[(c.x > 0.0f ? 1 : 0) + (c.z > 0.0f ? 2 : 0)];
		}
	}
	for (const int32_t n : quarter)
		KT1_CHECK(n > 150 && n < 350);                    // 250 each on average
	KT1_CHECK(RepeatCopyOf(Flares(1), 3).x != RepeatCopyOf(Flares(2), 3).x);
}

KT1_CASE("REPEAT-PLACE", "without a circle every copy stands at the middle and keeps the effect's own direction") {
	const RepeatPlan p = {5, 10, 0.0f, 0.5f, 1.0f, 3};
	for (int32_t i = 0; i < 5; ++i) {
		const RepeatCopy c = RepeatCopyOf(p, i);
		KT1_CHECK(!c.turned && c.x == 0.0f && c.z == 0.0f);
	}
}

KT1_CASE("REPEAT-LIMIT", "all spawners share one number of copies per frame; what does not fit waits, and does not wait for ever") {
	RepeatBudget b;
	KT1_CHECK_EQ(b.Take(100, 10, 30), 10);
	KT1_CHECK_EQ(b.Take(100, 10, 30), REPEATS_PER_FRAME - 10);
	KT1_CHECK_EQ(b.Take(100, 1, 30), 0);
	KT1_CHECK_EQ(b.Take(101, 1, 30), 1);
	KT1_CHECK_EQ(b.Take(101, -3, 30), 0);

	const RepeatPlan all = {5000, 0, 0.0f, 0.0f, 0.0f, 0};   // a wrong number in the data
	int32_t made = 0, frames = 0;
	for (; !RepeatOver(all, made, frames, 30); ++frames)
		made += b.Take(200 + frames, RepeatsDue(all, made, frames), 30);
	KT1_CHECK_EQ(made, MAX_REPEATS);
	KT1_CHECK_EQ(frames, 13);                                // 200 / 16, rounded up
	KT1_CHECK(!RepeatOver(all, 0, 24, 30) && RepeatOver(all, 0, 25, 30));
}

KT1_RATE_CASE("REPEAT-RATE", "the spawners' shared number of copies and the time a late one is given are the same a second at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	KT1_CHECK_EQ(RepeatsPerStep(sps) * sps, 480);
	const RepeatPlan all = {MAX_REPEATS, 0, 0.0f, 0.0f, 0.0f, 0};   // 200 copies due at once
	RepeatBudget b;
	int32_t made = 0, steps = 0;
	for (; !RepeatOver(all, made, steps, sps); ++steps)
		made += b.Take(steps, RepeatsDue(all, made, steps), sps);
	KT1_CHECK_EQ(made, MAX_REPEATS);
	const float took = static_cast<float>(steps) / sps, grace = static_cast<float>(RepeatGrace(sps)) / sps;
	KT1_CHECK(took > 0.4f && took <= 0.501f);            // 200 of 480 a second, in whole steps
	KT1_CHECK(Near(grace, 0.8f));
}
