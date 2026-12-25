/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/CrossField.h, engine-free: a look taken from the looks made before the units moved finds what a look made afterwards finds.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/CrossField.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace KT1::Core::Move;

namespace {
constexpr int QUADS = 4;
constexpr float QUAD = 128.0f;
struct Body { int id = 0; };

struct Rolls {
	uint32_t at = 7;
	float Next(float lo, float hi) { at = at * 1103515245u + 12345u; return lo + (hi - lo) * float((at >> 8) & 0xffff) / 65535.0f; }
};

std::vector<int> QuadsBy(float x, float z, float reach) {
	std::vector<int> out;
	const auto cell = [](float v) { return std::clamp(int(std::floor(v / QUAD)), 0, QUADS - 1); };
	for (int qz = cell(z - reach); qz <= cell(z + reach); ++qz)
		for (int qx = cell(x - reach); qx <= cell(x + reach); ++qx) out.push_back(qz * QUADS + qx);
	return out;
}

CrossLook LookOf(const CrossMover& m) { return {m.x, m.z, 80.0f + m.half * 4.0f, m.dirX, m.dirZ, m.half, 0.71f, 2.0f, 16.0f}; }

void Turn(CrossMover& m, float by) {
	const float x = m.dirX * std::cos(by) - m.dirZ * std::sin(by), z = m.dirX * std::sin(by) + m.dirZ * std::cos(by);
	m.dirX = x;
	m.dirZ = z;
}

struct Tally { int taken = 0, refused = 0, found = 0, differ = 0; };

// every unit looks, then moves by up to `step` and turns by up to `turn`; one in `jumpEvery` is thrown further
Tally Run(float step, float turn, int jumpEvery) {
	Tally t;
	Rolls roll;
	for (int round = 0; round < 20; ++round) {
		constexpr int N = 300;
		std::vector<Body> bodies(N);
		std::vector<CrossMover> movers(N);
		CrossField<Body> field;
		for (int i = 0; i < N; ++i) {
			bodies[i].id = i;
			CrossMover& m = movers[i];
			m = {roll.Next(0, QUADS * QUAD), roll.Next(0, QUADS * QUAD), roll.Next(6, 20), 1.0f, 0.0f, (i % 7 == 0) ? -1.0f : roll.Next(4, 16)};
			Turn(m, roll.Next(-3.14f, 3.14f));
		}
		field.Begin(N, QUADS * QUADS);
		for (int q = 0; q < QUADS * QUADS; ++q) {
			for (int i = 0; i < N; ++i) {
				const std::vector<int> in = QuadsBy(movers[i].x, movers[i].z, movers[i].r + 8.0f);
				if (std::find(in.begin(), in.end(), q) == in.end()) continue;
				if (field.Has(i)) field.AddAgain(i, &bodies[i]);
				else field.Add(i, &bodies[i], movers[i]);
			}
			field.EndQuad();
		}
		std::vector<CrossField<Body>::Ahead> ahead(N);
		for (int i = 0; i < N; ++i) {
			if (movers[i].half < 0.0f) continue;
			const CrossLook l = LookOf(movers[i]);
			field.BeginAhead(l, ahead[i]);
			for (const int q : QuadsBy(l.x, l.z, l.reach + CrossField<Body>::MOVE)) field.LookAhead(q, l, ahead[i]);
		}
		for (int i = 0; i < N; ++i) {
			CrossMover& m = movers[i];
			const float far = (jumpEvery > 0 && i % jumpEvery == 1) ? 30.0f : step;
			m.x += roll.Next(-far, far) * 0.7f;
			m.z += roll.Next(-far, far) * 0.7f;
			Turn(m, roll.Next(-turn, turn));
			if (jumpEvery > 0 && i % 70 == 0) m.half = 8.0f;   // one that stood starts
			if (m.half >= 0.0f) {
				const CrossLook l = LookOf(m);
				const std::vector<int> quads = QuadsBy(l.x, l.z, l.reach);
				std::vector<int> plain, taken;
				for (const int q : quads) field.Near(q, l, [&](const Body* b) { plain.push_back(b->id); });
				if (field.FromAhead(ahead[i], l, quads, [&](const Body* b) { taken.push_back(b->id); })) {
					t.taken++;
					t.found += int(plain.size());
					t.differ += int(taken != plain);
				} else {
					t.refused++;
					t.differ += int(!taken.empty());
				}
			}
			field.Set(i, m);
		}
	}
	return t;
}
}

KT1_CASE("MOVE-CROSS-AHEAD", "units that move and turn a little: every look is taken from the look ahead and finds the same units in the same order") {
	const Tally t = Run(3.9f, 0.09f, 0);
	KT1_CHECK_EQ(t.differ, 0);
	KT1_CHECK_EQ(t.refused, 0);
	KT1_CHECK(t.found > 1000);
}

KT1_CASE("MOVE-CROSS-AHEAD-STRAY", "some are thrown far or start to move: a look that may find one is made anew, the others still find the same") {
	const Tally t = Run(3.9f, 0.09f, 25);
	KT1_CHECK_EQ(t.differ, 0);
	KT1_CHECK(t.refused > 100);
	KT1_CHECK(t.taken > 1000);
}

KT1_CASE("MOVE-CROSS-AHEAD-CROWD", "all go too far: no look is taken from the look ahead") {
	const Tally t = Run(40.0f, 1.0f, 0);
	KT1_CHECK_EQ(t.differ, 0);
	KT1_CHECK(t.refused > t.taken * 10);
}
