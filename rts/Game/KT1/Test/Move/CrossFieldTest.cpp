/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/CrossField.h, engine-free: the give-way look finds the same units with and without the quads' line cones, and never leaves out
// one that the plain test keeps.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/CrossField.h"

#include <cmath>
#include <random>
#include <vector>

using namespace KT1::Core::Move;

namespace {

struct Mover { int id = 0; CrossMover m; };

constexpr float PI = 3.14159265f;
constexpr float MAX_COS = 0.71f;
constexpr int QUADS = 9, IN_QUAD = 21;

CrossMover MoverAt(std::mt19937& rng, int quad, float line, float spread) {
	std::uniform_real_distribution<float> u(0.0f, 1.0f);
	CrossMover m;
	m.x = (static_cast<float>(quad % 3) + u(rng)) * 128.0f;
	m.z = (static_cast<float>(quad / 3) + u(rng)) * 128.0f;
	m.r = 6.0f + 10.0f * u(rng);
	const float a = line + spread * (u(rng) * 2.0f - 1.0f);
	m.dirX = std::cos(a);
	m.dirZ = std::sin(a);
	m.half = u(rng) < 0.15f ? -1.0f : 4.0f + 8.0f * u(rng);   // some stand
	return m;
}

std::vector<int> Look(const CrossField<Mover>& field, const CrossLook& look, bool lines) {
	std::vector<int> found;
	for (int q = 0; q < QUADS; ++q) field.Near(q, look, lines, [&](Mover* u) { found.push_back(u->id); });
	return found;
}

} // namespace

KT1_CASE("CROSS-FIELD-CONE", "leaving whole quads out by their lines finds the same units in the same order, also after units turned") {
	std::mt19937 rng(7);
	std::uniform_real_distribution<float> u(0.0f, 1.0f);
	int found = 0, spared = 0;
	for (int round = 0; round < 600; ++round) {
		const float spread = (round % 4 == 0) ? 0.0f : (round % 4 == 1) ? 0.3f : (round % 4 == 2) ? 0.9f : PI;
		std::vector<Mover> movers(QUADS * IN_QUAD);
		CrossField<Mover> field;
		field.Begin(movers.size(), QUADS, MAX_COS);
		const float line = u(rng) * 2.0f * PI;
		for (int q = 0; q < QUADS; ++q) {
			for (int i = 0; i < IN_QUAD; ++i) {
				Mover& m = movers[q * IN_QUAD + i];
				m.id = q * IN_QUAD + i;
				m.m = MoverAt(rng, q, line + (q % 4 == 3 ? PI / 2 : 0.0f), spread);
				field.Add(m.id, &m, m.m);
			}
			field.EndQuad();
		}
		for (int turn = 0; turn < 3; ++turn) {
			for (int k = 0; k < 12; ++k) {
				const float a = (k % 4 == 0) ? line + PI * k / 24.0f : u(rng) * 2.0f * PI;
				const CrossLook look = {128.0f + 128.0f * u(rng), 128.0f + 128.0f * u(rng), 110.0f, std::cos(a), std::sin(a), 6.0f, MAX_COS, 2.0f, 16.0f};
				const auto plain = Look(field, look, false), quick = Look(field, look, true);
				KT1_CHECK(plain == quick);
				found += static_cast<int>(plain.size());
				// PARITY of the bound itself: one within 45 degrees of the look is never in the answer
				for (const int id : quick)
					KT1_CHECK(movers[id].m.dirX * look.dirX + movers[id].m.dirZ * look.dirZ < MAX_COS + 0.0011f);
			}
			// some units turn, stop or start in their own update
			for (int k = 0; k < 20; ++k) {
				Mover& m = movers[static_cast<size_t>(u(rng) * 0.999f * static_cast<float>(movers.size()))];
				m.m = MoverAt(rng, m.id / IN_QUAD, line, k % 5 == 0 ? PI : spread);
				field.Set(m.id, m.m);
			}
		}
		LineCone cone;
		cone.Add(std::cos(line), std::sin(line), MAX_COS + 0.001f);
		spared += cone.LeavesOut(std::cos(line + 0.6f), std::sin(line + 0.6f)) && !cone.LeavesOut(std::cos(line + 0.8f), std::sin(line + 0.8f));
	}
	KT1_CHECK(found > 1000);
	KT1_CHECK_EQ(spared, 600);
}
