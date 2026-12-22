/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/ReachFor.h, engine-free (DS-000083): the four-tier flying ship (t4_air_mega_y) against a dived submarine.

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/Orders/ReachFor.h"
#include "Game/KT1/Core/SubDive/LayerTarget.h"

using namespace KT1::Core;

namespace {
	constexpr unsigned int SURF = 1u << 2, UNDER = 1u << 3, AIR = 1u << 7;
	struct Gun { float range; unsigned int only; bool water; };

	float Reach(const std::vector<Gun>& guns, float longest, unsigned int cat, bool under) {
		return Orders::ReachFor(guns, longest,
			[&](const Gun& g) { return SubDive::LayerAllows(cat, g.only, g.water, false, under); },
			[](const Gun& g) { return g.range; });
	}
}

KT1_CASE("ORDER-REACH-BY-LAYER", "a hovering attacker closes in by the weapons that can take the target, not by its longest one") {
	const std::vector<Gun> guns{{240, SURF, false}, {960, AIR | SURF, false}, {400, SURF | UNDER, true}, {352, AIR | SURF, false}};
	KT1_CHECK(Reach(guns, 960, UNDER, true) == 400);   // only the torpedoes reach a dived submarine
	KT1_CHECK(Reach(guns, 960, SURF, false) == 960);   // surfaced: the lasers count
	KT1_CHECK(Reach(guns, 960, AIR, false) == 960);
	const std::vector<Gun> aa{{500, AIR, false}};
	KT1_CHECK(Reach(aa, 500, SURF, false) == 500);     // nothing can take it: the unit's longest, as before
}

KT1_CASE("CMB-004-K-REACH", "an attack order closes to the gun's range, not to the longer special shot's; the special shot's own order keeps it") {
	struct Shot { float range; bool manual; };
	const auto reach = [](const std::vector<Shot>& w, float longest, bool manualOrder) {
		return Orders::AttackReach(w, longest, manualOrder, [](const Shot& s) { return s.manual; }, [](const Shot& s) { return s.range; });
	};
	const std::vector<Shot> commander{{15 * 8, false}, {22 * 8, true}};   // REQ CMB-004 v6 SF-CMB-4: gun 15; the fixture's special shot 22
	KT1_CHECK(reach(commander, 22 * 8, false) == 15 * 8);
	KT1_CHECK(reach(commander, 22 * 8, true) == 22 * 8);
	const std::vector<Shot> only{{22 * 8, true}};
	KT1_CHECK(reach(only, 22 * 8, false) == 22 * 8);                      // nothing but the special shot: the unit's longest, as before
}
