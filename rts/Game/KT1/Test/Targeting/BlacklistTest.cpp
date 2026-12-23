/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: a weapon blacklists a target it keeps missing, then ages it out (port 06-066).

#include "Game/KT1/Core/Targeting/Blacklist.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-BLACKLIST-MISSES", "06-066: the 11th miss in a row blacklists the target and the count starts again") {
	int32_t misses = 0;
	for (int i = 0; i < 10; ++i) KT1_CHECK(!CountMiss(misses));
	KT1_CHECK(CountMiss(misses));
	KT1_CHECK_EQ(misses, 0);
	Blacklist list;
	BlacklistAdd(list, 7);
	KT1_CHECK(Blacklisted(list, 7));
	KT1_CHECK(!Blacklisted(list, 8));
	BlacklistAdd(list, 7);   // refreshed, not doubled
	KT1_CHECK_EQ(list.size(), size_t(1));
}

KT1_CASE("TGT-BLACKLIST-STOPPED", "pr-combat-03: a shot stopped by a shield or a projectile clears the count, one on another unit or the ground does not") {
	KT1_CHECK(ClearsMisses(7, 7));
	KT1_CHECK(ClearsMisses(SHOT_STOPPED, 7));
	KT1_CHECK(!ClearsMisses(8, 7));                  // another unit in the way
	KT1_CHECK(!ClearsMisses(SHOT_ON_NOTHING, 7));
	KT1_CHECK(!ClearsMisses(SHOT_ON_NOTHING, -1));   // no target: nothing was hit
	// ten misses, a shot into a shield, ten more: the target stays; the eleventh in a row after that gives it up
	int32_t misses = 0;
	const auto shot = [&misses](int32_t hit) {
		if (ClearsMisses(hit, 7)) { misses = 0; return false; }
		return CountMiss(misses);
	};
	for (int i = 0; i < 10; ++i) KT1_CHECK(!shot(SHOT_ON_NOTHING));
	KT1_CHECK(!shot(SHOT_STOPPED));
	for (int i = 0; i < 10; ++i) KT1_CHECK(!shot(SHOT_ON_NOTHING));
	KT1_CHECK(shot(8));
}

KT1_CASE("TGT-BLACKLIST-AGE", "06-066: an entry lasts 10 new targets, and goes at once when its target moves or is gone") {
	Blacklist list;
	BlacklistAdd(list, 1);
	BlacklistAdd(list, 2);
	BlacklistAdd(list, 3);
	for (int i = 0; i < 9; ++i) BlacklistAge(list, [](int32_t t) { return t != 2; });   // 2 moved
	KT1_CHECK(Blacklisted(list, 1));
	KT1_CHECK(!Blacklisted(list, 2));
	KT1_CHECK(Blacklisted(list, 3));
	BlacklistAdd(list, 3);   // missed again: refreshed
	BlacklistAge(list, [](int32_t) { return true; });   // the 10th aging
	KT1_CHECK(!Blacklisted(list, 1));
	KT1_CHECK(Blacklisted(list, 3));
	BlacklistAge(list, [](int32_t t) { return t != 3; });   // 3 gone
	KT1_CHECK(list.empty());
}
