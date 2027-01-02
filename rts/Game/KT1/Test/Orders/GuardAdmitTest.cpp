/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: Guard admission (GuardAdmit.h), DS-000061 and DS-000183.

#include <map>
#include <string>
#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/GuardAdmit.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::Orders;

namespace {
	struct Ord { bool guard; int on; bool internal; };
	bool Admit(int issuer, int target, const std::vector<Ord>& q) {
		return GuardAdmits(issuer, target, q,
			[](const Ord& o) { return o.internal; },
			[](const Ord& o) { return o.guard ? o.on : -1; });
	}
}

KT1_CASE("ORD-DS61-GUARD-SELF-REFUSED", "self and reciprocal Guard refused, other Guard admitted") {
	KT1_CHECK(!Admit(1, 1, {}));                                    // self
	KT1_CHECK(!Admit(1, 1, {{false, -1, false}}));                  // self, with a queue
	KT1_CHECK(Admit(1, 2, {}));                                     // idle target
	KT1_CHECK(Admit(1, 2, {{false, -1, false}}));                   // target moving
	KT1_CHECK(!Admit(1, 2, {{true, 1, false}}));                    // target guards the issuer
	KT1_CHECK(!Admit(1, 2, {{false, -1, true}, {true, 1, false}})); // its assist step first
	KT1_CHECK(Admit(1, 2, {{true, 3, false}}));                     // target guards someone else
	KT1_CHECK(Admit(1, 2, {{false, -1, false}, {true, 1, false}})); // a later Guard is not the current one
}

KT1_CASE("ORD-OR2C-FACTORY-GUARD-SHARED-LIST", "a factory guards a factory only when their build lists share a unit") {
	using List = std::map<int, std::string>;
	const List land = {{1, "t1_eng_a"}, {2, "t1_land_tank_a"}}, naval = {{1, "t1_nav_frig_a"}, {5, "t1_eng_a"}};
	const List other = {{1, "t1_eng_x"}, {2, "t1_land_tank_x"}}, gate = {{1, "t3_land_deputy_a"}};
	KT1_CHECK(SharesBuild(land, land) && SharesBuild(land, naval) && SharesBuild(naval, land));   // the engineer
	KT1_CHECK(!SharesBuild(land, other) && !SharesBuild(other, land));      // another side's
	KT1_CHECK(!SharesBuild(land, gate) && !SharesBuild(gate, naval));
	KT1_CHECK(SharesBuild(land, List{}) && SharesBuild(List{}, land));      // no list known: let in
}

KT1_CASE("ORD-DS183-FACTORY-GUARD-FACTORY-ONLY", "a factory guards factories only; an engineering station is no factory") {
	KT1_CHECK(FactoryGuardAdmits(true, true, true));      // factory on factory: assist
	KT1_CHECK(!FactoryGuardAdmits(true, true, false));    // factory on a tank or an engineer
	KT1_CHECK(!FactoryGuardAdmits(true, false, false));   // factory on a dead target
	KT1_CHECK(FactoryGuardAdmits(false, true, false));    // any other unit guards what it likes
	KT1_CHECK(FactoryGuardAdmits(false, true, true));
	KT1_CHECK(GuardFactory(true, Is("T1-BLD-FAC-LAND")) && GuardFactory(true, Is("T3-BLD-GATE")));
	KT1_CHECK(!GuardFactory(true, Is("T2-BLD-ENGSTN", Race::Arachnid, 2)) && !GuardFactory(true, Is("T2-BLD-ENGSTN", Race::Arachnid, 3)));
	KT1_CHECK(!GuardFactory(false, Is("T4-LAND-GIANT")) && !GuardFactory(false, {}));
	// a station keeps its Guard on a unit under construction
	KT1_CHECK(FactoryGuardAdmits(GuardFactory(true, Is("T2-BLD-ENGSTN", Race::Arachnid, 3)), true, false));
}
