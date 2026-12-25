/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/BlockLinks.h"
#include <algorithm>

KT1_CASE("MOVE-BLOCK-LINKS", "rr-052: a change works out again every link of the coarse path map whose way it lies on, and no other") {
	using namespace KT1::Core::Move;
	const auto side = [](int at, int first, int last) { return at < first? -1: (at > last? 1: 0); };

	// blocks 3..4 by 3..5 changed; every link of a map of 9 by 9 blocks, against its two blocks' rectangle
	const int x0 = 3, x1 = 4, z0 = 3, z1 = 5;
	for (int z = 0; z < 9; ++z) {
		for (int x = 0; x < 9; ++x) {
			const bool near = x >= x0 - 1 && x <= x1 + 1 && z >= z0 - 1 && z <= z1 + 1;
			for (int dir = 0; dir < 8; ++dir) {
				const int ox = x + LINK_STEPS[dir].x, oz = z + LINK_STEPS[dir].z;
				const bool touched = std::min(x, ox) <= x1 && std::max(x, ox) >= x0 && std::min(z, oz) <= z1 && std::max(z, oz) >= z0;
				const bool marked = near && ((LinksTouched(side(x, x0, x1), side(z, z0, z1)) >> dir) & 1) != 0;
				KT1_CHECK(marked == touched);
			}
		}
	}
	// L22675: a wall on the first column of a block. The way into it from the block before it, stored there as direction 0 (+x), was left as it was
	KT1_CHECK((LinksTouched(-1, 0) & 0x0f) == 0x03);   // +x and +x+z
	KT1_CHECK((LinksTouched(0, -1) & 0x0f) == 0x0e);   // +x+z, +z, -x+z
	KT1_CHECK((LinksTouched(1, 0) & 0x0f) == 0x08);    // -x+z
	KT1_CHECK(LinksTouched(0, 0) == 0xff);
}
