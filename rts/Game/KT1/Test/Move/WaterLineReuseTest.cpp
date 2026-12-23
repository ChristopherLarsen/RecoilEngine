/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/WaterLineReuse.h"

#include <numeric>

KT1_CASE("MOVE-SLOPE-STAND", "a footprint step is kept only when it changed the direction vectors and nothing else") {
	namespace R = KT1::Core::Move::WaterLineReuse;
	std::array<std::uint32_t, 48> before{};
	std::iota(before.begin(), before.end(), 100u);
	KT1_CHECK(R::OnlyDirsChanged(before, before));                     // flat ground: nothing changed
	for (std::size_t i = 0; i < before.size(); ++i) {
		auto after = before;
		after[i] ^= 1u;                                                // the last bit of one word
		const bool dir = i >= 9 && i < 18;                             // front, right, up (SnapWaterLine's order)
		KT1_CHECK(R::OnlyDirsChanged(before, after) == dir);
		if (dir) KT1_CHECK(R::DirsOf(after)[i - 9] == after[i]);
	}
	const R::Dirs dirs = R::DirsOf(before);
	KT1_CHECK(dirs.front() == before[9] && dirs.back() == before[17]);
}
