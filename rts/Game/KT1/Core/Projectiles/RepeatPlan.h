/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: RepeatPlan - one small effect played many times on a circle (CExpGenSpawner's "repeats"): when each copy is
//   due, where it stands and which way it points. Graphics only, unsynced: copies differ by a hash of the spawner's own seed, so a
//   plan needs no generator and may be read from any thread.
// PARITY: the original's warhead flares (AIFQuantumWarhead02 InnerCloudFlares): 50 of them, one each 0.05 to 0.15 s, at any angle,
//   4 map units out and half as much up, each drifting along its own offset.
// No engine include, no allocation.

#ifndef KT1_CORE_PROJECTILES_REPEAT_PLAN_H
#define KT1_CORE_PROJECTILES_REPEAT_PLAN_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Projectiles {

constexpr int32_t MAX_REPEATS = 200;           // DESIGN: of one spawner
constexpr int32_t REPEATS_PER_FRAME = 16;      // DESIGN: of all spawners together, in a step of 30 a second; the rest wait
// the same number a second at any rate, and the steps a late spawner is given (DESIGN: see RepeatOver)
constexpr int32_t RepeatsPerStep(int32_t stepsPerSecond) { return PerStep::Budget(REPEATS_PER_FRAME, stepsPerSecond); }
constexpr int32_t RepeatGrace(int32_t stepsPerSecond) { return 2 * (MAX_REPEATS / RepeatsPerStep(stepsPerSecond)); }

struct RepeatPlan {
	int32_t count = 1;       // copies; 1 or less: an ordinary spawner
	int32_t frames = 0;      // all of them over this time
	float circle = 0.0f;     // radius in elmos; 0: all in one place, along the effect's own direction
	float up = 0.0f;         // a copy points outward and this much up
	float random = 0.0f;     // 0: even steps and angles; 1: any angle, and gaps of 0.5 to 1.5 times the mean
	uint32_t seed = 0;
};

struct RepeatCopy {
	float x = 0.0f, z = 0.0f;                     // from the middle, elmos
	float dirX = 0.0f, dirY = 0.0f, dirZ = 0.0f;  // unit length
	bool turned = false;                          // false: no circle, the effect's own direction stays
};

constexpr int32_t RepeatCount(int32_t repeats) { return std::clamp<int32_t>(repeats, 1, MAX_REPEATS); }

// 0 to below 1, the same for the same seed and n
constexpr float RepeatShare(uint32_t seed, uint32_t n) {
	uint32_t h = seed ^ (n * 0x9E3779B9u);
	h = (h ^ (h >> 16)) * 0x85EBCA6Bu;
	h = (h ^ (h >> 13)) * 0xC2B2AE35u;
	h ^= h >> 16;
	return static_cast<float>(h >> 8) / 16777216.0f;
}

// frames after the start at which copy i is due; never earlier than the copy before it
constexpr float RepeatDue(const RepeatPlan& p, int32_t i) {
	const float gap = static_cast<float>(std::max<int32_t>(p.frames, 0)) / RepeatCount(p.count);
	const float shift = std::clamp(p.random, 0.0f, 1.0f) * 0.5f * (RepeatShare(p.seed, 2u * i) - 0.5f);
	return std::max(0.0f, (i + shift) * gap);
}

// how many copies are due at this age and not made yet
constexpr int32_t RepeatsDue(const RepeatPlan& p, int32_t made, int32_t age) {
	const int32_t count = RepeatCount(p.count);
	int32_t due = made;
	while (due < count && RepeatDue(p, due) <= age)
		++due;
	return due - made;
}

// all made; or so late, because the frames were full, that the blast is long past
constexpr bool RepeatOver(const RepeatPlan& p, int32_t made, int32_t age, int32_t stepsPerSecond) {
	return made >= RepeatCount(p.count) || age > 2 * std::max<int32_t>(p.frames, 0) + RepeatGrace(stepsPerSecond);
}

inline RepeatCopy RepeatCopyOf(const RepeatPlan& p, int32_t i) {
	RepeatCopy c;
	if (!(p.circle > 0.0f)) return c;
	constexpr float TURN = 6.2831853f;
	const float share = std::clamp(p.random, 0.0f, 1.0f) * (RepeatShare(p.seed, 2u * i + 1u) - 0.5f);
	const float angle = TURN * (static_cast<float>(i) / RepeatCount(p.count) + share);
	const float outX = std::sin(angle), outZ = std::cos(angle);
	const float length = std::sqrt(1.0f + p.up * p.up);
	c.x = outX * p.circle;
	c.z = outZ * p.circle;
	c.dirX = outX / length;
	c.dirY = p.up / length;
	c.dirZ = outZ / length;
	c.turned = true;
	return c;
}

// the copies all spawners may make in one frame; the caller keeps threads apart
struct RepeatBudget {
	int32_t frame = -1;
	int32_t used = 0;

	constexpr int32_t Take(int32_t now, int32_t wanted, int32_t stepsPerSecond) {
		if (now != frame) {
			frame = now;
			used = 0;
		}
		const int32_t given = std::clamp<int32_t>(wanted, 0, RepeatsPerStep(stepsPerSecond) - used);
		used += given;
		return given;
	}
};

} // namespace KT1::Core::Projectiles

#endif
