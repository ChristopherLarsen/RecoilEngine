/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: Guard admission (GuardAdmit.h), DS-000061.

#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/GuardAdmit.h"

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
