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

KT1_CASE("TGT-BLACKLIST-LIFT", "pr-combat-03: the list lifts when the shooter moves, an entry when its target moves; standing, it stays") {
	Blacklist list;
	for (int32_t t = 1; t <= 3; ++t) BlacklistAdd(list, t);
	BlacklistLift(list, true, [](int32_t) { return true; });
	KT1_CHECK_EQ(list.size(), size_t(3));
	BlacklistLift(list, true, [](int32_t t) { return t != 2; });
	KT1_CHECK(Blacklisted(list, 1) && !Blacklisted(list, 2) && Blacklisted(list, 3));
	KT1_CHECK_EQ(list[0].second, BLACKLIST_AGES);   // a look is no new target: nothing ages
	BlacklistLift(list, false, [](int32_t) { return true; });
	KT1_CHECK(list.empty());
}

KT1_CASE("TGT-BLACKLIST-ORDERED", "pr-combat-03: an ordered target is dropped until the gun's next look, but never by a mobile unit's first gun") {
	KT1_CHECK(!DropsOrdered(0, true));
	KT1_CHECK(DropsOrdered(0, false));   // a point defence
	KT1_CHECK(DropsOrdered(2, true));    // the third gun of a submarine
	for (int32_t f = 100; f < 112; ++f) {
		const int32_t at = NextLook(f, 5, 12);
		KT1_CHECK(at > f && at <= f + 12 && (at + 5) % 12 == 0);
	}
	KT1_CHECK_EQ(NextLook(100, 5, 1), 101);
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
