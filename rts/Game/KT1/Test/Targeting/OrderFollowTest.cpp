/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: weapons that cannot hit an ordered target keep picking their own (port 06-054).

#include "Game/KT1/Core/Targeting/OrderFollow.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-FORGET-REG", "06-054/063: callbacks release every old registration and preserve later assignments") {
	struct Slot { int reg, target, misses, nextScan; bool noticing; };
	std::vector<Slot> slots{{4, 4, 3, 90, true}, {4, 5, 1, 80, false}, {4, 4, 2, 50, false}};
	ForgetRegistration(slots, 4, 12);
	KT1_CHECK(!StillRegistered(slots, 4));
	KT1_CHECK(slots[0].target == -1 && !slots[0].noticing && slots[0].nextScan == 12 && slots[0].misses == 0);
	KT1_CHECK(slots[1].target == 5 && slots[1].nextScan == 80 && slots[1].misses == 1);
	KT1_CHECK(slots[2].target == -1 && slots[2].nextScan == 12 && slots[2].misses == 0);
}

KT1_CASE("TGT-SCRIPT-WAKE", "06-069: a late script wake runs once and preserves newer requests") {
	std::map<int, std::vector<int>> due{{8, {1, 2, 3}}, {9, {1, 3, 3}}, {12, {2}}};
	std::vector<int> next{-1, 8, 12, 9}, out;
	TakeDue(10, due, next, out);
	KT1_CHECK(out == std::vector<int>({1, 3}));
	KT1_CHECK(next[1] == -1 && next[3] == -1 && next[2] == 12 && due.size() == 1);
	out.clear();
	TakeDue(12, due, next, out);
	KT1_CHECK(out == std::vector<int>{2} && due.empty());
}

KT1_CASE("TGT-SHARED-REG", "06-062: a shared id stays registered until the last slot releases it") {
	struct Slot { int reg; };
	std::vector<Slot> slots{{5}, {5}};
	slots.front().reg = 7;
	KT1_CHECK(StillRegistered(slots, 5));
	slots.back().reg = -1;
	KT1_CHECK(!StillRegistered(slots, 5));
}

KT1_CASE("TGT-ORDER-FALLBACK", "06-054: under an attack order only the weapons that can hit the target follow it") {
	KT1_CHECK(WeaponOrderRole(false, false, false) == OrderRole::Free);   // no order: own targets
	KT1_CHECK(WeaponOrderRole(false, true, true) == OrderRole::Follow);   // can hit: takes the ordered target
	KT1_CHECK(WeaponOrderRole(false, true, false) == OrderRole::Free);    // cannot hit: keeps its own targets
	KT1_CHECK(WeaponOrderRole(true, true, true) == OrderRole::Hold);      // hold fire wins
	KT1_CHECK(WeaponOrderRole(true, false, false) == OrderRole::Hold);
	KT1_CHECK(CanTakeGroundOrder(true, false));
	KT1_CHECK(!CanTakeGroundOrder(false, false));                         // anti-air only: free under a ground order
	KT1_CHECK(!CanTakeGroundOrder(true, true));
}
