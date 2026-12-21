/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move FootprintStep: the blocking tests look at every square of a footprint (DS-000153).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/FootprintStep.h"

using KT1::Core::Move::NextFootprintSquare;

namespace {
// as the MoveMath loops: does a footprint of size x size squares at 0 see a one-square obstacle at (ox, oz)
bool Sees(int size, int ox, int oz) {
	for (int z = 0; z <= size - 1; z = NextFootprintSquare(z))
		for (int x = 0; x <= size - 1; x = NextFootprintSquare(x))
			if (x == ox && z == oz) return true;
	return false;
}
}

KT1_CASE("MOVE-FOOTPRINT-SQUARES", "DS-000153 a one-square obstacle is seen on every square of a footprint, and none beside it") {
	for (const int size : {1, 2, 3, 5, 7})
		for (int z = 0; z < size; ++z)
			for (int x = 0; x < size; ++x)
				KT1_CHECK(Sees(size, x, z));
	KT1_CHECK(!Sees(3, 3, 1));
	KT1_CHECK(!Sees(1, 1, 0));
}
