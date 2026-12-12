/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 recheck 01-033: synced math.random()'s draws, as LuaHandleSynced makes them from the synced generator.

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Common/LuaRandom.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Common;

struct Lcg {   // a seeded stand-in for gsRNG: the same seed gives the same draws
	uint32_t state = 1;
	void SetSeed(uint32_t s) { state = s; }
	uint32_t Next() { state = state * 1664525u + 1013904223u; return state >> 8; }
	uint32_t NextInt(uint32_t n) { return Next() % n; }
	float NextFloat() { return static_cast<float>(NextInt(1u << 16)) / static_cast<float>(1u << 16); }
};
struct Fixed {   // returns one value: the edges of [0, 1]
	float f = 0;
	uint32_t i = 0;
	uint32_t NextInt(uint32_t) { return i; }
	float NextFloat() { return f; }
};
std::vector<int> Draws(Lcg& g) {
	std::vector<int> out;
	for (int k = 0; k < 16; ++k) out.push_back(k % 2 ? LuaRandom::UpTo(g, 6) : LuaRandom::Between(g, -3, 3));
	return out;
}
}

KT1_CASE("LUARANDOM-RANGES", "recheck 01-033: math.random(u) is 1..u, math.random(a, b) is a..b, math.random() is [0, 1], edges included") {
	Lcg g;
	g.SetSeed(7);
	for (int k = 0; k < 2000; ++k) {
		const int u = LuaRandom::UpTo(g, 6);
		const int b = LuaRandom::Between(g, -2, 4);
		const float f = LuaRandom::Unit(g);
		KT1_CHECK(u >= 1 && u <= 6);
		KT1_CHECK(b >= -2 && b <= 4);
		KT1_CHECK(f >= 0 && f <= 1);
	}
	Fixed lo, hi;
	hi.f = 1;
	hi.i = 5;
	KT1_CHECK(LuaRandom::UpTo(lo, 6) == 1 && LuaRandom::UpTo(hi, 6) == 6);
	KT1_CHECK(LuaRandom::Between(lo, 3, 9) == 3 && LuaRandom::Between(hi, 3, 9) == 9);   // r == 1 clamps to upper
	KT1_CHECK(LuaRandom::Between(hi, 4, 4) == 4);
}

KT1_CASE("LUARANDOM-SEED", "recheck 01-033: draws follow the generator's seed: reseeding repeats them, another seed differs") {
	Lcg a, b;
	a.SetSeed(42);
	b.SetSeed(42);
	const std::vector<int> first = Draws(a);
	KT1_CHECK(first == Draws(b));
	a.SetSeed(42);
	KT1_CHECK(Draws(a) == first);   // math.randomseed(42) again: the same sequence
	a.SetSeed(43);
	KT1_CHECK(Draws(a) != first);
}
