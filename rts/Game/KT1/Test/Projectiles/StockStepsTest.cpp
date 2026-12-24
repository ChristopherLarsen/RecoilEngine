/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core cases: the engine's own weapons and shots at 30 and at 10 steps a second (SIM-10HZ-PLAN step 1b). Each case
//   does what the stock code does in its steps, with the numbers of that code, and compares the outcome in seconds.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Projectiles/StockSteps.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using KT1::Core::Rate;
namespace PerStep = KT1::Core::PerStep;
namespace StockSteps = KT1::Core::Projectiles::StockSteps;

bool Near(float a, float b, float by) { return std::fabs(a - b) <= by; }
float Seconds(int32_t steps, int32_t sps) { return static_cast<float>(steps) / sps; }
constexpr float TICK = 0.1f;   // PARITY:engine the original's step in seconds: no time can be nearer than half of it at 10
} // namespace

KT1_CASE("PRJ-STOCK-STEPS-30", "at 30 steps a second every number of the stock weapons is the one of before, to the last bit") {
	for (const float v : {0.0f, 0.06f, 0.2f, 3.3f, 40.0f, 134.7f, 3000.0f}) KT1_CHECK(StockSteps::Life(v, 30) == v);
	KT1_CHECK_EQ(StockSteps::Repeats(30), 1);
	KT1_CHECK(StockSteps::Back(0, 30) == 0.0f);
	for (const float s : {0.0f, 0.02f, 0.0333f, 0.375f, 0.3995f, 0.75f, 1.2785455f, 13.3928576f}) {   // lives of the parity set
		KT1_CHECK_EQ(StockSteps::Steps(s, 30), int(s * 30));
		KT1_CHECK_EQ(StockSteps::LifeSteps(s, 30), int(s * 30));
	}
	for (int32_t i = -300; i <= 100; ++i) {
		const float along = i * 0.05f, step = 3.7f;
		KT1_CHECK_EQ(StockSteps::InBombWindow(along, step, 30), along <= 0.0f && along >= -2.0f * step);
		KT1_CHECK_EQ(StockSteps::ArcTooShort(i * 0.01f, 30), i * 0.01f < 1.0f);
	}
	for (int32_t ttl = 1; ttl < 200; ++ttl) KT1_CHECK_EQ(ttl % Rate::Of30(32, 30) == 0, !(ttl & 31));   // the ground fire's hits
}

KT1_RATE_CASE("PRJ-STOCK-LIFE", "a life, a shield's recharge wait and a windup in seconds: cut off at 30, the nearest step at 10") {
	const int32_t sps = testCase.StepsPerSecond();
	const bool ten = sps == 10;
	KT1_CHECK_EQ(StockSteps::LifeSteps(0.3995f, sps), ten ? 4 : 11);   // was 3 at 10: a quarter short of its range
	KT1_CHECK_EQ(StockSteps::LifeSteps(0.375f, sps), ten ? 4 : 11);
	KT1_CHECK_EQ(StockSteps::LifeSteps(13.3928576f, sps), ten ? 134 : 401);
	KT1_CHECK_EQ(StockSteps::LifeSteps(0.04f, sps), 1);   // given: never "none given"
	KT1_CHECK_EQ(StockSteps::LifeSteps(0.0f, sps), 0);
	KT1_CHECK_EQ(StockSteps::Steps(0.04f, sps), ten ? 0 : 1);
	for (const float s : {0.375f, 0.75f, 0.857142866f, 1.16250002f, 1.2785455f, 2.4000001f})
		KT1_CHECK(Near(Seconds(StockSteps::LifeSteps(s, sps), sps), s, ten ? TICK / 2 + 1e-4f : 1.0f / 30 + 1e-4f));
}

KT1_RATE_CASE("PRJ-STOCK-COUNTS", "the frame counts of the stock weapons last as long at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	// target retry, log, fallback lives, dance, wobble, ground fire, starburst smoke, beam and hit looks, debris smoke
	for (const int32_t n : {65, 60, 25, 15, 1000, 100, 8, 16, 32, 20, 5, 33, 40, 10})
		KT1_CHECK(Near(Seconds(Rate::Of30(n, sps), sps), n / 30.0f, TICK / 2 + 1e-4f));
	// the smoke trail: a default of 2 s, as a weapon that names 60; a trail of every step stays one of every step
	KT1_CHECK_EQ(Rate::Of30(2 * PerStep::SET_AT, sps), 2 * sps);
	KT1_CHECK_EQ(Rate::Of30(1, sps), 1);
	KT1_CHECK_EQ(Rate::Of30(0, sps), 0);   // no hit frames: none
	KT1_CHECK(Near(StockSteps::Life(3000.0f, sps), 100.0f * sps, 0.01f));
}

KT1_RATE_CASE("PRJ-STOCK-SHARES", "drag, damping and a beam's fade keep the same share a second") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const float keep : {0.98f, 0.95f, 0.997f, 0.999f, 0.99f, 0.55f, 0.9f}) {
		float left = 1;
		for (int32_t i = 0; i < sps; ++i) left *= PerStep::Keep(keep, sps);
		KT1_CHECK(Near(left, std::pow(keep, 30.0f), 1e-4f));
	}
	// a burnt out missile: 0.55 of its speed after a second, and it has coasted as far to within a step
	float v = PerStep::Speed(10.0f, sps), way = 0;
	for (int32_t i = 0; i < sps; ++i) way += (v *= PerStep::Keep(0.98f, sps));
	KT1_CHECK(Near(v * sps, 300 * 0.5454843f, 0.05f));
	KT1_CHECK(Near(way, 222.7f, 5));
}

KT1_RATE_CASE("PRJ-STOCK-WAYS", "what is added each step comes to the same a second: a fade, a turn, a flame's spread and growth, a push") {
	const int32_t sps = testCase.StepsPerSecond();
	int32_t fade = 0;
	for (float left = 1; left > 0.01f; ++fade) left -= PerStep::Speed(0.2f, sps);   // a laser that has flown its range
	KT1_CHECK_EQ(fade, sps == 10 ? 2 : 5);
	fade = 0;
	for (float left = 1; left > 0.01f; ++fade) left -= PerStep::Speed(0.1f, sps);   // an EMG shot
	KT1_CHECK_EQ(fade, sps == 10 ? 4 : 10);
	KT1_CHECK(Near(PerStep::Speed(0.06f, sps) * sps, 1.8f, 1e-4f));   // a starburst's turn, radians a second
	KT1_CHECK(Near(PerStep::Speed(5.0f, sps) * sps, 150, 1e-3f));     // a hovering plane's torpedo leaves at 150 elmos a second
	// a flame's sideways spread (and a repulser's push) is added to the speed each step: after a second both speed and way agree
	float v = 0, way = 0, radius = 0;
	for (int32_t i = 0; i < sps; ++i) {
		way += v;
		v += PerStep::SpeedSq(0.01f, sps);
		radius += PerStep::Speed(1.5f, sps);
	}
	KT1_CHECK(Near(v * sps, 9, 1e-3f));
	KT1_CHECK(Near(way, 4.5f, 0.5f));
	KT1_CHECK(Near(radius, 45, 1e-3f));
	// out of fuel: gravity is given a step squared, and tips the missile by a way a step
	const float gravity = 0.04f * (30.0f / sps) * (30.0f / sps);
	KT1_CHECK(Near(StockSteps::Life(gravity, sps) * sps, 1.2f, 1e-3f));
}

KT1_RATE_CASE("PRJ-STOCK-DAMAGE", "a shot that burns on through its target and a fire on the ground do the same damage a second") {
	const int32_t sps = testCase.StepsPerSecond();
	float shot = 0, fire = 0;
	for (int32_t ttl = 10 * sps; --ttl > 0;) {
		shot += 7 * PerStep::Speed(1.0f, sps);
		if (ttl % Rate::Of30(32, sps) == 0) fire += 30;   // PARITY:stock 30 damage a hit
	}
	KT1_CHECK(Near(shot, 2100, 25));
	KT1_CHECK(Near(fire, 270, 0.1f));   // 9 hits in 10 s
}

KT1_RATE_CASE("PRJ-STOCK-BOMB", "a bomb leaves at the first look behind the target, and is never missed between two, a target that comes closer included") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const float speed : {40.0f, 144.0f, 210.0f}) {   // elmos a second
		const float step = speed / sps;
		for (const float closing : {0.8f, 1.0f, 1.3f, 1.45f})   // of the carrier's way a step
			for (int32_t phase = 0; phase < 16; ++phase) {
				int32_t looks = 0;
				float first = 1;
				for (float along = 100 + step * phase / 16; along > -100; along -= step * closing) {
					if (!StockSteps::InBombWindow(along, step, sps)) continue;
					if (looks++ == 0) first = along;
				}
				KT1_CHECK(looks >= 1);
				KT1_CHECK(first <= 0 && first >= -step * closing - 1e-3f);
			}
		KT1_CHECK(!StockSteps::InBombWindow(-speed * 0.16f, step, sps));   // it was two steps, 0.2 s, at 10
	}
	// the help sideways: 1 elmo in 1/30 s at most, so over the fall as far as the cross limit allows
	const float fall = 1.5f * sps;
	KT1_CHECK(Near(PerStep::Speed(1.0f, sps) * fall, 45, 1e-3f));
	KT1_CHECK(Near(PerStep::Speed(fall, sps), 45, 1e-3f));
}

KT1_RATE_CASE("PRJ-STOCK-ARC", "a missile's arc is looked at from the same flight time on") {
	const int32_t sps = testCase.StepsPerSecond();
	const auto shortFlight = [sps](float seconds) { return StockSteps::ArcTooShort(std::trunc(seconds * sps + 1e-3f) / 8, sps); };
	KT1_CHECK(shortFlight(0.2f));
	KT1_CHECK(!shortFlight(0.3f));   // was a straight line up to 0.8 s at 10
	KT1_CHECK(!shortFlight(0.8f));
}

KT1_RATE_CASE("PRJ-STOCK-INTERCEPT", "two shots that close on each other are seen to pass at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	const float a = 600.0f / sps, b = 600.0f / sps, reach = 24;   // elmos a step each; 40 between them in 1/30 s
	for (int32_t phase = 0; phase < 24; ++phase) {
		bool met = false;
		float gap = 400 + phase * 5.0f;
		for (int32_t n = 0; n < 2 * sps && !met; ++n) {
			gap -= a + b;
			for (int32_t i = 0; i < StockSteps::Repeats(sps); ++i) met |= std::fabs(gap + (a + b) * StockSteps::Back(i, sps)) < reach;
		}
		KT1_CHECK(met);
	}
}

KT1_RATE_CASE("PRJ-STOCK-REPEATS", "what happens each 1/30 s (a lightning's jitter, a torpedo's bubbles, sparks) happens as often, spread over the step") {
	const int32_t sps = testCase.StepsPerSecond();
	int32_t times = 0, bubbles = 0, next = 4;
	for (int32_t n = 0; n < 2 * sps; ++n)
		for (int32_t i = 0; i < StockSteps::Repeats(sps); ++i) {
			++times;
			if (--next == 0) { ++bubbles; next = 2; }
			KT1_CHECK(StockSteps::Back(i, sps) >= 0 && StockSteps::Back(i, sps) < 1);
		}
	KT1_CHECK_EQ(times, 60);
	KT1_CHECK_EQ(bubbles, 29);
	KT1_CHECK_EQ(Rate::Of30(12, sps) * StockSteps::Repeats(sps), 12);   // the fireball's sparks fit their 12 places
}

KT1_RATE_CASE("PRJ-STOCK-WOBBLE", "a missile's wobble turns to its new direction in the same time") {
	const int32_t sps = testCase.StepsPerSecond();
	const int32_t period = Rate::Of30(16, sps);
	float dir = 0;
	for (int32_t i = 0; i < period; ++i) dir += (1.0f - 0.0f) * (1.0f / period);
	KT1_CHECK(Near(dir, 1, 1e-5f));
	KT1_CHECK(Near(Seconds(period, sps), 16 / 30.0f, TICK / 2));
}

KT1_RATE_CASE("PRJ-STOCK-DEBRIS", "debris leaves its unit as fast at both rates, and takes the same part of the unit's speed along") {
	const int32_t sps = testCase.StepsPerSecond();
	KT1_CHECK(Near(PerStep::Speed(6.0f, sps) * sps, 180, 1e-3f));
	KT1_CHECK(Near(PerStep::Speed(1.2f, sps) * sps, 36, 1e-3f));
	for (const float speed : {91.0f, 120.0f, 300.0f, 900.0f}) {   // elmos a second; 90 is the limit
		const float way = speed / sps;
		KT1_CHECK(way * way > PerStep::SpeedSq(9.0f, sps));
		KT1_CHECK(Near(StockSteps::DebrisCarried(way, sps) * sps, (3 + std::sqrt(speed / 30 - 3)) * 30, 0.05f));
	}
	KT1_CHECK(!(89.0f / sps * (89.0f / sps) > PerStep::SpeedSq(9.0f, sps)));
	const float limit = std::sqrt(std::nextafter(PerStep::SpeedSq(9.0f, sps), 1e6f));
	KT1_CHECK(StockSteps::DebrisCarried(limit, sps) >= PerStep::Speed(3.0f, sps));   // no root of less than nothing at the limit
}

KT1_RATE_CASE("PRJ-STOCK-APEX", "a missile behind the top of its arc eases towards its target by the same share a second") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const float ratio : {0.02f, 0.1f, 0.4f}) {
		float down = 0, up = -0.5f;   // to a target below, and from under a target above
		for (int32_t n = 0; n < sps / 2; ++n)
			for (int32_t i = 0; i < StockSteps::Repeats(sps); ++i) {
				down = StockSteps::EaseBehindApex(down, -0.6f, ratio, false);
				up = StockSteps::EaseBehindApex(up, 0.3f, ratio, true);
			}
		const float left = std::pow(1 - ratio, 15.0f);
		KT1_CHECK(Near(down, -0.6f + 0.6f * left, 1e-4f));
		KT1_CHECK(Near(up, 0.3f - 0.8f * left, 1e-4f));
	}
}

KT1_CASE("PRJ-STOCK-APEX-30", "the easing behind the apex and the debris are the ones of before at 30, to the last bit") {
	for (int32_t i = -10; i <= 10; ++i)
		for (int32_t j = -10; j <= 10; ++j)
			for (const float ratio : {0.0f, 0.07f, 0.9f, 3.1f})
				for (const bool under : {false, true}) {
					const float dirY = i * 0.0977f, targetY = j * 0.0931f;
					float old = dirY;
					const float dirDiff = std::fabs(targetY - old);
					if (((targetY - old) > 0.0f) && under) old += (dirDiff * ratio);
					else old -= (dirDiff * ratio);
					KT1_CHECK(StockSteps::EaseBehindApex(dirY, targetY, ratio, under) == old);
				}
	for (const float way : {3.001f, 4.7f, 11.3f, 40.0f}) KT1_CHECK(StockSteps::DebrisCarried(way, 30) == 3.0f + std::sqrt(way - 3.0f));
	for (const float way : {1.2f, 5.0f, 6.0f, 9.0f}) KT1_CHECK(PerStep::Speed(way, 30) == way && PerStep::SpeedSq(way, 30) == way);
}
