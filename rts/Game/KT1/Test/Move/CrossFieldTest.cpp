/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/CrossField.h, engine-free: neither look leaves out a unit that the full test (CSupComGroundMoveType::GiveWayAmong) goes on with,
// and the exact one (kt1crowdfast 128) keeps few others.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/CrossField.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

using namespace KT1::Core::Move;

namespace {
// the full test's own sums, as GiveWayAmong writes them
bool Wanted(const CrossLook& l, const CrossMover& m) {
	const float dx = m.x - l.x, dz = m.z - l.z;
	if (m.half < 0.0f || dx * dx + dz * dz >= (l.reach + m.r) * (l.reach + m.r))
		return false;
	const float cos = l.dirX * m.dirX + l.dirZ * m.dirZ;
	if (cos < -0.7f) {
		const float along = dx * l.dirX + dz * l.dirZ;
		return along > 0.0f && along < l.half * 10.0f && std::fabs(dx * -l.dirZ + dz * l.dirX) < l.half + m.half;
	}
	if (std::fabs(cos) > l.maxCos)
		return false;
	const float det = l.dirX * m.dirZ - l.dirZ * m.dirX;
	const float a = (dx * m.dirZ - dz * m.dirX) / det;
	const float b = (dx * l.dirZ - dz * l.dirX) / det;
	const float need = l.half + m.half + l.margin;
	const float room = a - need;
	return room > 0.0f && room <= l.look && b > -need;
}
}

KT1_CASE("MOVE-CROSS-FIELD", "the look on the copies keeps every unit the full test goes on with, and the exact one few more") {
	std::mt19937 dice(11);
	const auto in = [&](float lo, float hi) { return lo + (hi - lo) * float(dice() % 100000) / 100000.0f; };
	long wanted = 0, loose = 0, exact = 0, missed = 0;
	for (int round = 0; round < 400; ++round) {
		constexpr int N = 60;
		// far from the origin as on a large map, where the rounding of places is coarsest
		const float cx = in(500.0f, 16000.0f), cz = in(500.0f, 16000.0f);
		const auto mover = [&] {
			CrossMover m{cx + in(-110.0f, 110.0f), cz + in(-110.0f, 110.0f), in(5.0f, 30.0f)};
			// a third drive square to the map, so that lines are at right angles, opposite and level
			const float turn = dice() % 3 == 0 ? float(dice() % 8) * 0.78539816f : in(0.0f, 6.2831853f);
			m.dirX = std::cos(turn);
			m.dirZ = std::sin(turn);
			m.half = dice() % 9 == 0 ? -1.0f : in(4.0f, 16.0f);
			return m;
		};
		std::vector<CrossMover> movers(N);
		std::vector<int> ids(N);
		CrossField<int> field;
		field.Begin(N, 1);
		for (int i = 0; i < N; ++i) {
			ids[i] = i;
			movers[i] = mover();
			field.Add(i, &ids[i], movers[i]);
		}
		field.EndQuad();
		for (int n = 0; n < 40; ++n) {
			const CrossMover me = mover();
			const float half = std::fabs(me.half);
			CrossLook look{me.x, me.z, 80.0f + half * 4.0f, me.dirX, me.dirZ, half, 0.71f, 2.0f, 16.0f};
			std::vector<char> kept[2] = {std::vector<char>(N), std::vector<char>(N)};
			for (const bool e: {false, true}) {
				look.exact = e;
				int last = -1;
				bool ordered = true;
				field.Near(0, look, [&](int* id) { kept[e][*id] = 1; ordered = ordered && *id > last; last = *id; });
				KT1_CHECK(ordered);
			}
			for (int i = 0; i < N; ++i) {
				const bool w = Wanted(look, movers[i]);
				wanted += w;
				loose += kept[0][i];
				exact += kept[1][i];
				missed += w && (!kept[0][i] || !kept[1][i]);
			}
		}
	}
	KT1_CHECK(missed == 0);
	KT1_CHECK(wanted > 5000);
	KT1_CHECK(exact < wanted + wanted / 10);
	KT1_CHECK(loose > exact * 2);
}

KT1_CASE("MOVE-CROSS-CONES", "leaving out eight units at once that drive one way finds the same units, also after the units turned") {
	std::mt19937 dice(23);
	const auto in = [&](float lo, float hi) { return lo + (hi - lo) * float(dice() % 100000) / 100000.0f; };
	long found = 0;
	for (int round = 0; round < 300; ++round) {
		constexpr int N = 60;
		const float way = in(0.0f, 6.2831853f);
		const float spread = std::array{0.01f, 0.3f, 0.8f, 3.2f}[round % 4];   // from a column to a melee
		const auto mover = [&](float wide) {
			CrossMover m{5000.0f + in(-110.0f, 110.0f), 5000.0f + in(-110.0f, 110.0f), in(5.0f, 30.0f)};
			const float turn = way + in(-wide, wide);
			const float length = in(0.9996f, 1.0004f);   // the most CrossLine lets by
			m.dirX = std::cos(turn) * length;
			m.dirZ = std::sin(turn) * length;
			m.half = dice() % 9 == 0 ? -1.0f : in(4.0f, 16.0f);
			return m;
		};
		std::vector<int> ids(N);
		CrossField<int> field;
		field.Begin(N, 1);
		for (int i = 0; i < N; ++i) {
			ids[i] = i;
			field.Add(i, &ids[i], mover(spread));
		}
		field.EndQuad();
		for (int n = 0; n < 60; ++n) {
			const CrossMover me = mover(1.6f);
			const float half = std::fabs(me.half);
			CrossLook look{me.x, me.z, 80.0f + half * 4.0f, me.dirX, me.dirZ, half, 0.71f, 2.0f, 16.0f, true};
			std::vector<int> kept[2];
			for (const bool c: {false, true}) {
				look.cones = c;
				field.Near(0, look, [&](int* id) { kept[c].push_back(*id); });
			}
			KT1_CHECK(kept[0] == kept[1]);
			found += long(kept[0].size());
			field.Set(int(dice() % N), mover(n % 10 == 0 ? 3.2f : spread));
		}
	}
	KT1_CHECK(found > 5000);
}

KT1_CASE("MOVE-CROSS-CONE", "a cone rules out only lines that none of its own crosses, and a column's does rule out") {
	std::mt19937 dice(29);
	const auto in = [&](float lo, float hi) { return lo + (hi - lo) * float(dice() % 100000) / 100000.0f; };
	long out = 0, column = 0, wrong = 0;
	for (int round = 0; round < 20000; ++round) {
		CrossCone cone;
		const float way = in(0.0f, 6.2831853f), wide = in(0.0f, 1.2f), me = way + in(-1.5f, 1.5f);
		float low = 1.0f;
		for (int i = 0; i < 8; ++i) {
			const float turn = way + in(-wide, wide);
			cone.Widen(std::cos(turn), std::sin(turn));
			low = std::min(low, std::cos(turn - me));
		}
		const bool same = cone.SameWay(std::cos(me), std::sin(me), 0.711f);
		out += same;
		wrong += same && low < 0.711f;
		column += wide < 0.1f && std::fabs(me - way) < 0.3f && !same;
	}
	KT1_CHECK(wrong == 0 && column == 0 && out > 1000);
	KT1_CHECK(CrossCone().SameWay(1.0f, 0.0f, 0.711f));   // no line at all
}
