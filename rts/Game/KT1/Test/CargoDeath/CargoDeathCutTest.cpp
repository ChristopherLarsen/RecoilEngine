/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/CargoDeath, engine-free: the landing offsets of a destroyed transport's cargo (ord_cargo_death.lua R7, R8).

#include "../KT1Test.h"

#include <cmath>
#include <utility>
#include <vector>

#include "Game/KT1/Core/CargoDeath/CargoDeathState.h"

using namespace KT1::Core::CargoDeath;

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("CARGODEATH-CUT-SPREAD", "each offset from the transport's centre is cut to the spread of the cargo; nearer ones stay") {
	std::vector<std::pair<float, float>> off = {{3, 0}, {-1, 0}, {0, 20}};   // spread: |(3,0)-(0,20)| = sqrt(409)
	Cut(off);
	const float spread = std::sqrt(409.0f);
	KT1_CHECK(Near(off[0].first, 3) && Near(off[0].second, 0));
	KT1_CHECK(Near(off[1].first, -1) && Near(off[1].second, 0));
	KT1_CHECK(Near(off[2].first, 0) && Near(off[2].second, 20));                 // 20 < spread: kept
	std::vector<std::pair<float, float>> far = {{50, 0}, {52, 0}};               // spread 2: both cut to 2 along their direction
	Cut(far);
	KT1_CHECK(Near(far[0].first, 2) && Near(far[1].first, 2));
	std::vector<std::pair<float, float>> one = {{7, 7}};                         // a single rider: spread 0, lands at the centre
	Cut(one);
	KT1_CHECK(Near(one[0].first, 0) && Near(one[0].second, 0));
	(void)spread;
}
