/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Targeting/VisitsAhead.h, engine-free: the rules by which a step's visits are decided before the pass that carries them out.

#include "Game/KT1/Test/KT1Test.h"

#include "Game/KT1/Core/Targeting/VisitsAhead.h"

using namespace KT1::Core::Targeting;

namespace {
struct Slot {
	int target = -1, reg = -1, nextScan = 0;
	bool operator==(const Slot&) const = default;
};
}

KT1_CASE("TGT-AHEAD-GROUPS", "a unit that is due and has a focus is one group of two visits; the order stays") {
	std::vector<VisitGroup> groups{{99, 9}};
	GroupVisits({2, 5, 5, 7}, groups);
	KT1_CHECK(groups == std::vector<VisitGroup>({{2, 1}, {5, 2}, {7, 1}}));
	GroupVisits({}, groups);
	KT1_CHECK(groups.empty());
}

KT1_CASE("TGT-AHEAD-SECOND", "a second visit is decided early only after a first that changed nothing outside the guns") {
	AheadVisit<Slot> a;
	a.Begin({{4, 4, 0}, {-1, -1, 9}});
	KT1_CHECK(SecondAhead(a));
	a.guns[1].target = 6;   // to be registered as a shooter first
	KT1_CHECK(!SecondAhead(a));
	a.guns[1].reg = 6;
	KT1_CHECK(SecondAhead(a));
	a.calls.push_back({WeaponCall::Kind::Attack, 1, 6});
	KT1_CHECK(!SecondAhead(a));
}

KT1_CASE("TGT-AHEAD-FRESH", "a used record starts as a new one, and differs by any part of the answer") {
	const std::vector<Slot> guns{{4, 4, 0}};
	AheadVisit<Slot> used, fresh;
	used.Begin({{1, 2, 3}, {4, 5, 6}});
	used.calls.push_back({WeaponCall::Kind::Drop, 1});
	used.next[1] = 8;
	used.done = 2;
	used.scans = used.holds = 3;
	used.Begin(guns);
	fresh.Begin(guns);
	KT1_CHECK(used == fresh);
	used.next[0] = 7;
	KT1_CHECK(!(used == fresh));
	used.Begin(guns);
	used.calls.push_back({WeaponCall::Kind::Ground, 0, -1, true});
	fresh.calls.push_back({WeaponCall::Kind::Ground, 0, -1, false});
	KT1_CHECK(!(used == fresh));
}

KT1_CASE("TGT-AHEAD-NEXT", "the next visit: the earliest of the guns' hold checks and scans, never this step") {
	KT1_CHECK(NextVisitOf(std::vector<Slot>{}, 1, 10, 3) == -1);
	KT1_CHECK(NextVisitOf(std::vector<Slot>{{-1, -1, 25}, {-1, -1, 18}}, 1, 10, 3) == 18);
	KT1_CHECK(NextVisitOf(std::vector<Slot>{{-1, -1, 10}}, 1, 10, 3) == 11);
	// a held target: the next step whose number with the unit's id is a multiple of the check
	for (int unit = 0; unit < 3; ++unit) {
		const int next = NextVisitOf(std::vector<Slot>{{4, 4, 0}}, unit, 10, 3);
		KT1_CHECK(next > 10 && next <= 13 && (next + unit) % 3 == 0);
	}
}
