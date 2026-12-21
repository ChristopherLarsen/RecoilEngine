/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Rally/WalledIn.h, engine-free (DS-000102): one wall on the exit path is gone round, a closed ring holds the unit.

#include "../KT1Test.h"

#include "Game/KT1/Core/Rally/WalledIn.h"

using namespace KT1::Core::Rally;

namespace {
	constexpr float FX = 1000, FZ = 2000;   // a factory of 8 x 8 squares: half side 32 elmos
	constexpr float TANK = 12, OUT = 128;   // a tank of 3 x 3 squares

	// walls of one square close round the factory's footprint, `gap` squares left open in the middle of the east side
	std::vector<Slab> Ring(int gap) {
		std::vector<Slab> walls;
		int open = gap;
		for (int i = -5; i < 5; ++i) {
			for (int j = -5; j < 5; ++j) {
				if (i != -5 && i != 4 && j != -5 && j != 4) continue;
				if (i == 4 && j >= -1 && open > 0) { --open; continue; }
				walls.push_back({FX + i * 8 + 4, FZ + j * 8 + 4, 4, 4});
			}
		}
		return walls;
	}
}

KT1_CASE("RALLY-WALLED-IN", "FAC-002 R14: a single wall on the exit path does not hold a new unit, walls all round do") {
	KT1_CHECK(!WalledIn(FX, FZ, TANK, OUT, {}));
	KT1_CHECK(!WalledIn(FX, FZ, TANK, OUT, {{FX + 36, FZ + 4, 4, 4}}));   // one wall east of it
	KT1_CHECK(WalledIn(FX, FZ, TANK, OUT, Ring(0)));
	KT1_CHECK(WalledIn(FX, FZ, TANK, OUT, Ring(2)));     // too narrow for the tank
	KT1_CHECK(!WalledIn(FX, FZ, TANK, OUT, Ring(3)));    // just wide enough
	KT1_CHECK(WalledIn(FX + 4, FZ - 3, TANK, OUT, Ring(0)));   // a build point off the centre
}
