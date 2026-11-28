/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 EFFECTS draw: the seeded generator (LUA-FREE D03).

#include "Game/KT1/Draw/FxCommon/FxRandom.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxDraw {
namespace {
constexpr uint64_t MULTIPLIER = 16807;        // DESIGN: the minimal standard generator, as the Lua effects use it
constexpr uint64_t MODULUS = 2147483647;      // DESIGN: its modulus, 2^31 - 1
constexpr uint64_t MIX = 2654435761u;         // DESIGN: spreads two or three numbers over the seed
constexpr int HALF = 32;                      // DESIGN: folds the high half of a mixed word into the low one
}

void Random::Seed(uint32_t seed) {
	state = static_cast<uint32_t>(seed % MODULUS);
	if (state == 0) state = 1;     // 0 would give 0 for ever
}

void Random::SeedFrom(uint32_t a, uint32_t b, uint32_t c) {
	uint64_t h = (static_cast<uint64_t>(a) + 1) * MIX;
	h = ((h ^ (h >> HALF)) + b + 1) * MIX;
	h = ((h ^ (h >> HALF)) + c + 1) * MIX;
	Seed(static_cast<uint32_t>(h ^ (h >> HALF)));
	Unit();     // near seeds give near first numbers: step on
	Unit();
}

float Random::Unit() {
	state = static_cast<uint32_t>((state * MULTIPLIER) % MODULUS);
	const float u = static_cast<float>(state) / static_cast<float>(MODULUS);
	return std::min(u, std::nextafter(1.0f, 0.0f));     // the largest states round to 1 as floats
}

float Random::Range(float lo, float hi) { return lo + (hi - lo) * Unit(); }

float Random::Signed() {
	const float u = Unit();
	return u + u - 1.0f;
}

int32_t Random::Int(int32_t lo, int32_t hi) {
	if (hi <= lo) return lo;
	const int32_t span = hi - lo + 1;
	return lo + std::min(static_cast<int32_t>(Unit() * static_cast<float>(span)), span - 1);
}

} // namespace KT1::FxDraw
