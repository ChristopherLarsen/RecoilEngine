/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders: VisibleQueue (DS-000060), the queue as the player sees it.

#include "../KT1Test.h"
#include <vector>

#include "Game/KT1/Core/Orders/VisibleQueue.h"

namespace {
struct O { int id = 0; bool internal = false; };
}

KT1_CASE("ORD-DS60-VISIBLE-QUEUE", "internal entries hidden anywhere; the waypoint step shows as Move") {
	using KT1::Core::Orders::VisibleQueue;
	// internal work before, between and after player orders is all hidden
	const std::vector<O> q = {{10, true}, {20, false}, {10, true}, {39401, true}, {15, true}, {16, false}};
	const auto v = VisibleQueue(q);
	KT1_CHECK(v.size() == 3);
	KT1_CHECK(v[0].id == 20 && !v[0].internal);
	KT1_CHECK(v[1].id == 10 && !v[1].internal);   // the waypoint step shows as Move
	KT1_CHECK(v[2].id == 16);
	// the limit counts shown entries only
	const auto two = VisibleQueue(q, 2);
	KT1_CHECK(two.size() == 2 && two[1].id == 10);
	KT1_CHECK(VisibleQueue(q, 0).empty());
	KT1_CHECK(VisibleQueue(std::vector<O>{{10, true}}).empty());
}
