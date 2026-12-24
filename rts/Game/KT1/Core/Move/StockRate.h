/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Move: StockRate - the stock movers' and path finders' numbers, set at 30 steps a second, for another rate (SIM-10HZ step 1d).
// Common/PerStep.h has the plain conversions (a speed, a share kept, a load). Here are the rules it does not cover. Each is the stock
//   rule at 30, to the last bit: one pass, no extra arithmetic but x 1.
// Where a rule feeds on its own result (a push that closes an overlap, a share of a queue) it runs once for each 30th of a second in the
//   step, on a local copy: the rate must divide 30.
// Only + - * /, std::sqrt and std::ceil, so every client gets the same bits. No engine include, no allocation.

#ifndef KT1_CORE_MOVE_STOCK_RATE_H
#define KT1_CORE_MOVE_STOCK_RATE_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Move::StockRate {

// 30ths of a second in a step
constexpr int32_t Passes(int32_t stepsPerSecond) { return PerStep::SET_AT / stepsPerSecond; }

// a look ahead of so many 30ths, in steps: not rounded, it multiplies a way a step
constexpr float Look(float steps, int32_t stepsPerSecond) {
	return steps * (static_cast<float>(stepsPerSecond) / static_cast<float>(PerStep::SET_AT));
}
// a way a step as a way a 30th, for damage and limits that were set on that number
constexpr float In30(float perStep, int32_t stepsPerSecond) { return Look(perStep, stepsPerSecond); }

// The least acceleration and braking of a mover, elmos a 30th squared: only a guard against a definition without one. The slowest unit
// has 0.0053. The stock 0.01 (9 elmos a second squared) lifted 39 units of the design data over their own values.
constexpr float ACCEL_LEAST = 0.0001f;

// the share of the way to its aim a value goes in a step (x += (aim - x) * share), or loses to friction
constexpr float Follow(float share, int32_t stepsPerSecond) {
	return stepsPerSecond == PerStep::SET_AT ? share : 1.0f - PerStep::Keep(1.0f - share, stepsPerSecond);
}

// ground friction as a force: what the speed is multiplied by. scale * coeff is the share of the speed lost in a 30th
constexpr float Friction(float scale, float coeff, float mass, int32_t stepsPerSecond) {
	return stepsPerSecond == PerStep::SET_AT ? scale * (coeff * mass) : Follow(std::min(scale * coeff, 1.0f), stepsPerSecond) * mass;
}

// x = x * keep + noise, a new draw each step: what the noise is multiplied by, so that x wanders as far at any rate
inline float NoiseGain(float keep, int32_t stepsPerSecond) {
	if (stepsPerSecond == PerStep::SET_AT) return 1.0f;
	float sum = 0.0f, part = 1.0f;
	for (int32_t n = Passes(stepsPerSecond); n > 0; --n) { sum += part; part *= keep * keep; }
	return std::sqrt(sum);
}

// The push between two overlapping units, or a unit and a loose prop: half the overlap a 30th, an overlap under 1 elmo counting as 1.
// slide is the sum of 1 / overlap, the sideways part. The other side of the pair takes the rest of each push, so the overlap closes by
// all of it; later passes stop once it has. A step's push stays under the stock limit at any rate: more could carry a unit over a square
// that UpdatePos does not test.
struct Separation { float push, slide; };
constexpr float PUSH_MOST = 16.0f;   // elmos, two squares
inline Separation Separate(float overlap, int32_t stepsPerSecond) {
	Separation s{0.0f, 0.0f};
	const bool touching = overlap > 0.0f;
	for (int32_t n = Passes(stepsPerSecond); n > 0; --n) {
		const float pen = std::max(overlap, 1.0f);
		const float push = std::min(PUSH_MOST, pen * 0.5f);
		s.push += push;
		s.slide += 1.0f / pen;
		overlap -= push;
		if (touching && overlap <= 0.0f) break;
	}
	s.push = std::min(PUSH_MOST, s.push);
	return s;
}

// map blocks a step takes from a queue: a share of what waits, within least and most, each 30th
inline int32_t BlocksDue(int32_t queued, float share, float scale, int32_t least, int32_t most, int32_t stepsPerSecond) {
	int32_t due = 0;
	for (int32_t n = Passes(stepsPerSecond); n > 0; --n) {
		const int32_t now = std::clamp(static_cast<int32_t>(std::ceil(queued * share * scale)), least, most);
		due += now;
		queued -= now;
		if (queued <= 0) break;
	}
	return due;
}

// a control surface: the shares of the new angle and of the last two
struct ControlMix { float now, last, before; };
constexpr ControlMix ControlMemory(int32_t stepsPerSecond) {
	constexpr ControlMix STOCK{0.6f, 0.3f, 0.1f};
	if (stepsPerSecond == PerStep::SET_AT) return STOCK;
	// from rest at the last angle: what is left of it after the step
	float left = 1.0f, prev = 1.0f;
	for (int32_t n = Passes(stepsPerSecond); n > 0; --n) {
		const float next = STOCK.last * left + STOCK.before * prev;
		prev = left;
		left = next;
	}
	return {1.0f - left, left, 0.0f};
}

// levelling out by a fixed turn a 30th while the error is over band: the turn of this step. byPass: what one turn takes off the error
inline float TrimTurn(float turn, float error, float byPass, float band, int32_t stepsPerSecond) {
	float sum = turn;
	error = std::fabs(error);
	for (int32_t n = Passes(stepsPerSecond); n > 1; --n) {
		error -= byPass;
		if (!(error > band)) break;
		sum += turn;
	}
	return sum;
}

} // namespace KT1::Core::Move::StockRate

#endif
