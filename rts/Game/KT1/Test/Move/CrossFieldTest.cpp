/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/CrossField.h, engine-free: neither look leaves out a unit that the full test (CSupComGroundMoveType::GiveWayAmong) goes on with,
// and the exact one (kt1crowdfast 128) keeps few others.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/CrossField.h"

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
		const float way = -(dx * m.dirX + dz * m.dirZ);   // the far one is measured along the other's line, and may lie behind this one's own heading
		return (along > 0.0f && along < l.half * 10.0f && std::fabs(dx * -l.dirZ + dz * l.dirX) < l.half + m.half)
			|| (way > 0.0f && along < l.farLook && std::fabs(dx * m.dirZ - dz * m.dirX) < l.half + m.half + l.beside);
	}
	if (cos > l.maxCos) {   // it drives this one's way (SupComBrakeBehind)
		const float along = dx * l.dirX + dz * l.dirZ;
		return along > 0.0f && along < l.behindLook + m.half && std::fabs(dx * -l.dirZ + dz * l.dirX) < l.half + m.half;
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
			if (n % 2 == 1) {   // with the long look at those that come the other way (SupComHeadOnLook)
				look.farLook = look.reach * 2.0f;
				look.beside = 4.0f;
			}
			if (n % 4 >= 2)
				look.behindLook = in(10.0f, 60.0f);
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
