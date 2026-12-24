/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core cases: the stock move types' and path finders' numbers at both rates (SIM-10HZ step 1d). Each rate case plays the rule for
// some seconds and compares ways, times and loads with what the stock rule gives at 30 steps a second.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/StockRate.h"
#include "Game/KT1/Test/KT1Test.h"

namespace PerStep = KT1::Core::PerStep;
namespace SR = KT1::Core::Move::StockRate;
using KT1::Core::Rate;

namespace {
constexpr int32_t AT = PerStep::SET_AT;
bool Close(float a, float b, float by) { return std::fabs(a - b) <= by; }
int32_t Steps(float seconds, int32_t sps) { return static_cast<int32_t>(seconds * sps + 0.5f); }

// a skid on flat ground, as UpdateSkid: the way slid, in elmos, and the seconds to a stop
struct Slide { float way, seconds; };
Slide SlideOut(float elmosPerSecond, int32_t sps) {
	float speed = elmosPerSecond / sps, way = 0;
	int32_t n = 0;
	for (; speed > 0 && n < 100 * sps; ++n) {
		speed *= 1.0f - std::min(1.0f, PerStep::SpeedSq(0.35f, sps) / speed);
		way += speed;
	}
	return {way, static_cast<float>(n) / sps};
}
// what is left of an overlap when the pair takes the whole push between them
float OverlapAfter(float overlap, float seconds, int32_t sps) {
	for (int32_t n = Steps(seconds, sps); n > 0 && overlap > 0; --n) overlap -= SR::Separate(overlap, sps).push;
	return overlap;
}
// seconds until a queue of changed map blocks is worked off
float SecondsToClear(int32_t queued, int32_t inPart, int32_t least, int32_t most, int32_t sps) {
	int32_t n = 0;
	for (; queued > 0 && n < 1000 * sps; ++n) queued -= SR::BlocksDue(queued, 1.f / inPart, 1.f, least, most, sps);
	return static_cast<float>(n) / sps;
}
} // namespace

KT1_CASE("MOVE-STOCK-ACCEL-FLOOR", "ships and the largest units keep the acceleration of their data; only a unit without one gets the floor") {
	// the data's own, elmos a 30th squared: a battleship of the design data and one of the original's (2.75 a second squared, 8 elmos each)
	for (const float own : {0.0053333f, 0.008f, 2.75f * 8 / (AT * AT)})
		KT1_CHECK(std::max(SR::ACCEL_LEAST, own) == own && own > 50 * SR::ACCEL_LEAST);
	KT1_CHECK(std::max(SR::ACCEL_LEAST, 0.0f) > 0);
}

KT1_RATE_CASE("MOVE-STOCK-ACCEL", "a battleship and the slowest unit speed up alike at both rates, and so does a unit held to the floor") {
	const int32_t sps = testCase.StepsPerSecond();
	const float least = PerStep::SpeedSq(SR::ACCEL_LEAST, sps);
	// a second squared: the original's battleship, the design data's, its slowest unit, and a definition without one
	for (const float own : {2.75f * 8, 7.2f, 4.8f, 0.0f}) {
		const float rate = std::max(least, own / (sps * sps));   // the definition for the rate
		float speed = 0;
		for (int32_t n = 0; n < sps; ++n) speed += rate;
		KT1_CHECK(Close(speed * sps, own > 0 ? own : 0.09f, 0.001f));   // elmos a second after a second
	}
}

KT1_CASE("MOVE-STOCK-RATE-30", "at 30 steps a second each rule is the stock one, to the last bit") {
	for (const float v : {0.0f, 0.0001f, 0.033f, 0.05f, 0.1f, 0.35f, 0.5f, 1.0f, 5.0f, 20.0f, 60.0f, -3.3f}) {
		KT1_CHECK(SR::Look(v, AT) == v && SR::In30(v, AT) == v && SR::Follow(v, AT) == v);
		KT1_CHECK(SR::TrimTurn(0.02f, v, 0.02f, 0.01f, AT) == 0.02f);
	}
	KT1_CHECK(SR::NoiseGain(0.9f, AT) == 1.0f);
	for (const float scale : {0.0f, 0.7f, 1.0f, 3.3f})
		for (const float mass : {1.0f, 37.7f, 54000.0f}) KT1_CHECK(SR::Friction(scale, 0.1f, mass, AT) == scale * (0.1f * mass));
	for (float pen = -20.0f; pen < 50.0f; pen += 0.37f) {
		const SR::Separation s = SR::Separate(pen, AT);
		const float stock = std::max(pen, 1.0f);
		KT1_CHECK(s.push == std::min(16.0f, stock * 0.5f) && s.slide == 1.0f / stock);
	}
	constexpr SR::ControlMix mix = SR::ControlMemory(AT);
	KT1_CHECK(mix.now == 0.6f && mix.last == 0.3f && mix.before == 0.1f);
	for (const uint32_t part : {1u, 2u, 5u, 17u})
		for (const float scale : {0.5f, 1.0f, 2.0f})
			for (int32_t queued = 1; queued < 4000; queued += 7) {
				const int32_t most = std::max<int32_t>(part >> 1, 1);
				const int32_t due = std::ceil(static_cast<size_t>(queued) * (1.f / (part << 2)) * scale);
				KT1_CHECK_EQ(SR::BlocksDue(queued, 1.f / (part << 2), scale, 1, most, AT), std::max(1, std::min(due, most)) + 0);
				const int32_t other = std::ceil(queued * (1.f / 128) * scale);
				KT1_CHECK_EQ(SR::BlocksDue(queued, 1.f / 128, scale, 0, 16, AT), std::max(0, std::min(other, 16)) + 0);
			}
}

KT1_RATE_CASE("MOVE-STOCK-SKID", "a skid slides as far and as long, and an impact does the same damage, at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const float speed : {60.0f, 150.0f, 300.0f}) {
		const Slide s = SlideOut(speed, sps), stock = SlideOut(speed, AT);
		KT1_CHECK(Close(s.seconds, speed / 315.0f, 0.101f));   // 0.35 a step a step of 30: 315 elmos a second a second
		KT1_CHECK(Close(s.way, stock.way, speed * 0.04f));     // within the longer step's own error: half a step more
		KT1_CHECK(Close(SR::In30(speed / sps, sps), speed / AT, 0.0001f));   // damage and minCollisionSpeed
	}
	// down a slope: a tenth of the speed goes in each 30th
	float left = 1;
	for (int32_t n = 0; n < sps; ++n) left *= PerStep::Keep(1.0f - 0.1f * 0.9f, sps);
	KT1_CHECK(Close(left, std::pow(0.91f, 30.0f), 0.0001f));   // KT1 lint: allow frame-literal the stock second
}

KT1_RATE_CASE("MOVE-STOCK-FRICTION", "a wreck, a landed aircraft and a skidding unit lose as much speed to the ground in the same time at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	// as GetDragAccelerationVec: the friction force on the speed, by the mass, never more than the speed
	const auto slide = [](float speed, float seconds, float scale, float coeff, int32_t rate) {
		float v = speed / rate, way = 0;
		for (int32_t n = Steps(seconds, rate); n > 0; --n) {
			v -= std::min(v, v * SR::Friction(scale, coeff, 540.0f, rate) / 540.0f);
			way += v;
		}
		return Slide{way, v * rate};   // the way, and the speed left in elmos a second
	};
	for (const float scale : {0.0f, 0.5f, 1.0f, 2.0f})
		for (const float coeff : {0.01f, 0.1f, 0.3f})   // a unit's default, a feature and a landed aircraft, a hard brake
			for (const float seconds : {0.1f, 0.5f, 2.0f}) {
				const Slide s = slide(90.0f, seconds, scale, coeff, sps), stock = slide(90.0f, seconds, scale, coeff, AT);
				KT1_CHECK(Close(s.seconds, stock.seconds, 0.01f));
				KT1_CHECK(Close(s.way, stock.way, 90.0f / AT));   // the longer step's own error: under a 30th of a second of the first speed
			}
	KT1_CHECK(slide(90.0f, 0.1f, 1.0f, 1.0f, sps).seconds == 0.0f);   // a full share stops it in a step
	KT1_CHECK(slide(90.0f, 0.1f, 2.0f, 1.5f, sps).seconds == 0.0f);   // and more than that never turns it round
}

KT1_RATE_CASE("MOVE-STOCK-SPIN", "a thrown unit's spin is the same at both rates: it counts in 30ths of a second") {
	const int32_t sps = testCase.StepsPerSecond();
	float speed = 0, accel = 0.02f, stockSpeed = 0, stockAccel = 0.02f;
	for (int32_t n = 0; n < 2 * sps; ++n)
		for (int32_t k = SR::Passes(sps); k > 0; --k) { speed += accel; speed *= 0.999f; accel *= 0.95f; }
	for (int32_t n = 0; n < 2 * AT; ++n) { stockSpeed += stockAccel; stockSpeed *= 0.999f; stockAccel *= 0.95f; }
	KT1_CHECK(speed == stockSpeed && accel == stockAccel);
}

KT1_RATE_CASE("MOVE-STOCK-DROP", "cargo falls at the same steady speed, and as far, within a step's own error, at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	const float gravity = 39.2f / (sps * sps);   // elmos a step a step
	constexpr float DRAG = 0.02f;                // of the speed's square: it needs no conversion
	float speed = 0, way = 0;
	for (int32_t n = 0; n < Steps(1.0f, sps); ++n) { speed += gravity; speed -= std::min(speed, DRAG * speed * speed); way += speed; }
	KT1_CHECK(Close(way, 17.5f, 2.0f));
	for (int32_t n = 0; n < 60 * sps; ++n) { speed += gravity; speed -= std::min(speed, DRAG * speed * speed); }
	KT1_CHECK(Close(speed * sps, std::sqrt(39.2f / DRAG) - 39.2f / sps, 0.01f));   // gravity comes before drag: a step of it is not in yet
}

KT1_RATE_CASE("MOVE-STOCK-PUSH", "two overlapping ships, or a unit and a loose prop, come apart in the same time at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const float overlap : {0.3f, 1.0f, 4.0f, 9.0f, 16.0f}) {
		KT1_CHECK(Close(OverlapAfter(overlap, 0.1f, sps), OverlapAfter(overlap, 0.1f, AT), 0.0001f));
		KT1_CHECK(Close(OverlapAfter(overlap, 0.5f, sps), OverlapAfter(overlap, 0.5f, AT), 0.0001f));
	}
	KT1_CHECK(OverlapAfter(16.0f, 0.5f, sps) <= 0);
	KT1_CHECK(SR::Separate(100.0f, sps).push == SR::PUSH_MOST);   // a step's push never grows: UpdatePos tests its end only
	// apart, but too close: a steady 15 elmos a second
	KT1_CHECK(Close(SR::Separate(-1.0f, sps).push * sps, 15.0f, 0.001f));
	// the sideways part: 1 / overlap a 30th
	KT1_CHECK(Close(SR::Separate(-1.0f, sps).slide * sps, static_cast<float>(AT), 0.001f));
}

KT1_RATE_CASE("MOVE-STOCK-HOVER", "a hovering aircraft pitches, banks, settles and drifts alike at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	float pitch = 0, bank = 0, rise = 1;
	for (int32_t n = 0; n < sps; ++n) {
		pitch += (1 - pitch) * SR::Follow(0.05f, sps);
		bank += PerStep::Speed(0.03f, sps);
		rise *= PerStep::Keep(0.95f, sps);
	}
	KT1_CHECK(Close(pitch, 1 - 0.2146388f, 0.0001f) && Close(rise, 0.2146388f, 0.0001f) && Close(bank, 0.9f, 0.0001f));
	// the wind: as strong at any rate (its mean square), and forgotten as fast
	const float keep = PerStep::Keep(0.9f, sps), gain = SR::NoiseGain(0.9f, sps);
	KT1_CHECK(Close(gain * gain / (1 - keep * keep), 1 / (1 - 0.81f), 0.001f));
	KT1_CHECK(Close(std::pow(keep, static_cast<float>(sps)), std::pow(0.9f, 30.0f), 0.0001f));   // KT1 lint: allow frame-literal the stock second
	// looks for others in the air at least each 0.14 s
	const int32_t every = Rate::Of30(4, sps);
	KT1_CHECK(every >= 1 && static_cast<float>(every) / sps < 0.14f);
}

KT1_RATE_CASE("MOVE-STOCK-WINGS", "a stock winged aircraft looks as far ahead, steers and levels out alike at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	const float step = 90.0f / sps;   // 90 elmos a second
	KT1_CHECK(Close(step * SR::Look(20.0f, sps), 60.0f, 0.001f) && Close(step * SR::Look(60.0f, sps), 180.0f, 0.001f));
	KT1_CHECK(Close(PerStep::Speed(1.5f, sps) * sps, 45.0f, 0.001f));   // the speed gates
	// the controls: a full deflection is there in 0.1 s, and the shares are a whole
	const SR::ControlMix mix = SR::ControlMemory(sps);
	KT1_CHECK(Close(mix.now + mix.last + mix.before, 1.0f, 0.0001f));
	float now = 0, before = 0;
	for (int32_t n = Steps(0.1f, sps); n > 0; --n) {
		const float next = mix.now + mix.last * now + mix.before * before;
		before = now;
		now = next;
	}
	KT1_CHECK(Close(now, 0.934f, 0.05f));
	// levelling out by 0.02 a 30th from 0.3: there after half a second and it does not swing over
	float bank = 0.3f;
	for (int32_t n = Steps(0.5f, sps); n > 0; --n) {
		if (bank > 0.01f) bank -= SR::TrimTurn(0.02f, bank, 0.02f, 0.01f, sps);
		KT1_CHECK(bank > -0.0101f);
	}
	KT1_CHECK(bank <= 0.0101f);
	// a loop back is taken by chance in each look: as likely within 0.1 s
	float none = 1;
	for (int32_t n = Steps(0.1f, sps); n > 0; --n) none *= PerStep::Keep(0.3f, sps);
	KT1_CHECK(Close(none, 0.027f, 0.0001f));
}

KT1_RATE_CASE("MOVE-STOCK-PATHS", "changed map blocks reach the route costs, and a blocked unit asks again, in the same time at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	for (const int32_t queued : {1, 10, 200, 3000}) {
		KT1_CHECK(Close(SecondsToClear(queued, 20, 1, 2, sps), SecondsToClear(queued, 20, 1, 2, AT), 0.101f));      // 5 blocks of 16: most 2
		KT1_CHECK(Close(SecondsToClear(queued, 128, 0, 16, sps), SecondsToClear(queued, 128, 0, 16, AT), 0.101f));  // the other path finder
	}
	KT1_CHECK_EQ(SR::BlocksDue(0, 1.f / 128, 1.f, 0, 16, sps), 0);
	KT1_CHECK_EQ(Rate::Of30(60, sps), 2 * sps);    // pfRepathDelayInFrames
	KT1_CHECK_EQ(Rate::Of30(150, sps), 5 * sps);   // pfRepathMaxRateInFrames
	KT1_CHECK_EQ(Rate::Of30(3, sps) * 10, sps);    // groundUnitCollisionAvoidanceUpdateRate: 0.1 s
	KT1_CHECK_EQ(Rate::Of30(15, sps) * 2, sps);    // dead paths: 0.5 s
	KT1_CHECK_EQ(PerStep::Budget(1, sps) * sps, AT);
	KT1_CHECK(Close(SR::Look(5.0f, sps) / sps, 1.0f / 6, 0.0001f));   // the stock reverse choice's allowance
}
