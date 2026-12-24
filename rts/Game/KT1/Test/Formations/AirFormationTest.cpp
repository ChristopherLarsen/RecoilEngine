/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 air formation cases (FRM-001 v10): the chevrons of formations.lua BlockBuilderAir/GetChevronPosition and the
// Growth T3 bombers of BlockBuilderAirT3Bombers, at our values (half-step 0.52, row step 0.87, depth step 1.74,
// block step 2.55, strat factor 1.23, grid 1.32 / +2.1). The step is the cell of the median footprint (categorizeUnits.lua:237-242,
// 281-299): footprint 1 gives max(1.32, 3.1) = 3.1.

#include <cmath>
#include <vector>

#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;

namespace {

LayoutValues AirF() {
	LayoutValues F;
	F.spacingExtra = 3;
	F.air.hasAir = true;
	F.air.halfStep = static_cast<Num>(0.52);
	F.air.rowStep = static_cast<Num>(0.87);
	F.air.depthStep = static_cast<Num>(1.74);
	F.air.blockStep = static_cast<Num>(2.55);
	F.air.stratFactor = static_cast<Num>(1.23);
	F.air.gridFraction = static_cast<Num>(1.32);
	F.air.gridAbsolute = static_cast<Num>(2.1);
	F.air.chevronSize = 5;
	F.air.stratWideOver = 20;
	F.air.attackWidths = {1, 3, 3, 5, 5, 5, 5, 7, 7, 7, 7, 7, 7, 9, 9, 9, 9, 9, 9, 9, 9, 11};
	F.air.growthWidths = {1, 1, 3, 3, 3, 3, 5, 5, 5, 5, 5, 5, 7, 7, 7, 7, 7, 7, 7, 7, 9};
	return F;
}
int32_t NoRank(int32_t n) { return n; }

Member Flyer(UnitId id, int32_t priority = 4, Num footprint = 1, bool strat = false) {
	Member m;
	m.id = id;
	m.role = Role::Support;
	m.def = 1;
	m.footprint = footprint;
	m.speed = 50;
	m.fly = true;
	m.airPriority = priority;
	m.stratBomber = strat;
	m.cat = CategoryOf(m);
	return m;
}

const Slot* Find(const std::vector<Slot>& s, UnitId id) {
	for (const Slot& x: s)
		if (x.id == id) return &x;
	return nullptr;
}
bool Near(Num a, Num b) { return std::fabs(a - b) < static_cast<Num>(0.0001); }

} // namespace

KT1_CASE("FRM-AIR-CHEVRON", "BlockBuilderAir (Line, 6 fliers, priority 4): a chevron of 5 about the apex, the sixth alone behind it; an even remainder under a chevron skips the apex") {
	// spacing 3.1: (pos,col,len) = (1,1,0) (0,0); (2,1,0) (-0.52,-0.87) -> (-1.612,2.697); (3,1,0) -> (1.612,2.697);
	// (4,1,0) (-1.04,-1.74) -> (-3.224,5.394); (5,1,0) -> (3.224,5.394); the chevron completes with 1 left: a new row,
	// (1,1,1) y = -1.74 -> (0,5.394). Two units: 2 < 5 and even, so pos starts at 2: (-1.612,2.697), (1.612,2.697).
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) m.push_back(Flyer(id));
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, AirF(), NoRank, s), static_cast<Num>(3.1));
	KT1_CHECK_EQ(s.size(), size_t(6));
	KT1_CHECK(Near(Find(s, 1)->across, 0) && Near(Find(s, 1)->behind, 0));
	KT1_CHECK(Near(Find(s, 2)->across, static_cast<Num>(-1.612)) && Near(Find(s, 2)->behind, static_cast<Num>(2.697)));
	KT1_CHECK(Near(Find(s, 3)->across, static_cast<Num>(1.612)) && Near(Find(s, 3)->behind, static_cast<Num>(2.697)));
	KT1_CHECK(Near(Find(s, 4)->across, static_cast<Num>(-3.224)) && Near(Find(s, 4)->behind, static_cast<Num>(5.394)));
	KT1_CHECK(Near(Find(s, 5)->across, static_cast<Num>(3.224)) && Near(Find(s, 5)->behind, static_cast<Num>(5.394)));
	KT1_CHECK(Near(Find(s, 6)->across, 0) && Near(Find(s, 6)->behind, static_cast<Num>(5.394)));
	KT1_CHECK(m[0].cat == Category::Front && s[0].cat == Category::Front);
	std::vector<Member> two = {Flyer(1), Flyer(2)};
	std::vector<Slot> t;
	Slots(two, Kind::Line, AirF(), NoRank, t);
	KT1_CHECK_EQ(t.size(), size_t(2));
	KT1_CHECK(Near(Find(t, 1)->across, static_cast<Num>(-1.612)) && Near(Find(t, 1)->behind, static_cast<Num>(2.697)));
	KT1_CHECK(Near(Find(t, 2)->across, static_cast<Num>(1.612)) && Near(Find(t, 2)->behind, static_cast<Num>(2.697)));
}

KT1_CASE("FRM-AIR-STRAT", "BlockBuilderAirT3Bombers (Compact, strat bombers): leader, then 2-wide lines, 3-wide past 20, at 1.23 times the spacing") {
	// spacing 3.1 * 1.23 = 3.813: leader (1,1,0) (0,0); line 1 col 1 (1,1,1) behind 1.74 -> (0,6.63462);
	// col 2 (1,2,1) across 2.55, behind 0.87 -> (9.72315,3.31731). 20 in lines of 2: cols 1,2 only, no negative across;
	// 22 in lines of 3: col 3 is on an odd column, its across is negative.
	std::vector<Member> m;
	for (UnitId id = 1; id <= 3; ++id) m.push_back(Flyer(id, 4, 1, true));
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Compact, AirF(), NoRank, s), static_cast<Num>(3.1));
	KT1_CHECK_EQ(s.size(), size_t(3));
	KT1_CHECK(Near(Find(s, 1)->across, 0) && Near(Find(s, 1)->behind, 0));
	KT1_CHECK(Near(Find(s, 2)->across, 0) && Near(Find(s, 2)->behind, static_cast<Num>(6.63462)));
	KT1_CHECK(Near(Find(s, 3)->across, static_cast<Num>(9.72315)) && Near(Find(s, 3)->behind, static_cast<Num>(3.31731)));
	for (const int32_t count: {20, 22}) {
		std::vector<Member> many;
		for (UnitId id = 1; id <= count; ++id) many.push_back(Flyer(id, 4, 1, true));
		std::vector<Slot> out;
		Slots(many, Kind::Compact, AirF(), NoRank, out);
		KT1_CHECK_EQ(out.size(), static_cast<size_t>(count));
		bool negative = false;
		for (const Slot& x: out) negative = negative || x.across < 0;
		KT1_CHECK(negative == (count > 20));
	}
}

KT1_CASE("FRM-AIR-LARGE", "MO4: a place for large fliers is as large as its footprint occurs often, the original's quirk (PARITY: lua/formations.lua:1291-1360; 1295 takes the count for the size)") {
	// Two fliers of footprint 1 and two of 6: step 3.1, so the large ones are 2 cells wide, and both footprints occur twice: places of
	// size 2. The first is the middle of row 1; the middle of row 2 is 1.74 from it, under 2, so the next is column 3 there, (-2.55, 0.87)
	std::vector<Member> m{Flyer(1), Flyer(2), Flyer(3, 4, 6), Flyer(4, 4, 6)};
	const auto at = [](const std::vector<Slot>& s, UnitId id, double across, double behind) {
		const Slot* x = Find(s, id);
		return x != nullptr && Near(x->across, static_cast<Num>(across)) && Near(x->behind, static_cast<Num>(behind));
	};
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, AirF(), NoRank, s), static_cast<Num>(3.1));
	KT1_CHECK_EQ(s.size(), size_t(4));
	KT1_CHECK(at(s, 3, 0, 0) && at(s, 4, -7.905, 2.697));
	KT1_CHECK(at(s, 1, -1.612, 2.697) && at(s, 2, 1.612, 2.697));
	// five and three: no footprint occurs twice, so nobody has a place of size 2, and the large ones fly in the chevrons as the small do
	std::vector<Member> none, small;
	for (UnitId id = 1; id <= 8; ++id) {
		none.push_back(Flyer(id, 4, id > 5 ? 6 : 1));
		small.push_back(Flyer(id));
	}
	std::vector<Slot> a, b;
	KT1_CHECK_EQ(Slots(none, Kind::Line, AirF(), NoRank, a), Slots(small, Kind::Line, AirF(), NoRank, b));
	KT1_CHECK_EQ(a.size(), size_t(8));
	for (const Slot& x: a) KT1_CHECK(at(b, x.id, x.across, x.behind));
	// the T3 bombers, laid before, still count: with one of footprint 6 the other large flier has a place, without it none
	std::vector<Member> with{Flyer(1), Flyer(2), Flyer(3, 4, 6, true), Flyer(4, 4, 6)}, without{Flyer(1), Flyer(2), Flyer(3, 4, 1, true), Flyer(4, 4, 6)};
	Slots(with, Kind::Compact, AirF(), NoRank, s);
	KT1_CHECK(at(s, 4, 0, 0));
	Slots(without, Kind::Compact, AirF(), NoRank, s);
	KT1_CHECK(Find(s, 4) != nullptr && !at(s, 4, 0, 0));
}

KT1_CASE("FRM-AIR-SHARED", "MO4: a place takes a large flier of each group, a kind of one tier, and a chevron leaves out no point: two quirks of the original (PARITY: lua/formations.lua:1087-1110, 1112-1177)") {
	// Two footprints of 1 and two of 6, as in FRM-AIR-LARGE: two places, the middle of row 1 and (-7.905, 2.697)
	const auto large = [](UnitId id, int32_t priority, int32_t tier) { Member m = Flyer(id, priority, 6); m.tier = tier; return m; };
	const auto at = [](const std::vector<Slot>& s, UnitId id, double across, double behind) {
		const Slot* x = Find(s, id);
		return x != nullptr && Near(x->across, static_cast<Num>(across)) && Near(x->behind, static_cast<Num>(behind));
	};
	std::vector<Slot> s;
	// of two kinds, and of one kind in two tiers: both on the first place. Of one group: one on each
	std::vector<Member> kinds{Flyer(1), Flyer(2), large(3, 4, 2), large(4, 6, 2)}, tiers{Flyer(1), Flyer(2), large(3, 4, 1), large(4, 4, 2)};
	std::vector<Member> same{Flyer(1), Flyer(2), large(3, 4, 2), large(4, 4, 2)};
	Slots(kinds, Kind::Line, AirF(), NoRank, s);
	KT1_CHECK(at(s, 3, 0, 0) && at(s, 4, 0, 0));
	Slots(tiers, Kind::Line, AirF(), NoRank, s);
	KT1_CHECK(at(s, 3, 0, 0) && at(s, 4, 0, 0));
	Slots(same, Kind::Line, AirF(), NoRank, s);
	KT1_CHECK(at(s, 3, 0, 0) && at(s, 4, -7.905, 2.697));
	// the plan keeps them there: each its own slot, at one point
	Plan plan;
	MakePlan(kinds, {0, 0, 0, 1, 1, 8}, AirF(), NoRank, plan);
	KT1_CHECK_EQ(plan.slots.size(), size_t(4));
	const Slot *a = Find(plan.slots, 3), *b = Find(plan.slots, 4);
	KT1_CHECK(a != nullptr && b != nullptr && a->across == b->across && a->behind == b->behind);
	// five small ones and two large: the middle of the first chevron is the point a large one has
	std::vector<Member> apex{Flyer(1), Flyer(2), Flyer(3), Flyer(4), Flyer(5), large(6, 6, 2), large(7, 6, 2)};
	Slots(apex, Kind::Line, AirF(), NoRank, s);
	KT1_CHECK(at(s, 6, 0, 0) && at(s, 1, 0, 0));
	// and a T3 bomber's: the leader's, with three others behind it
	std::vector<Member> strat{Flyer(1, 4, 1, true), Flyer(2), Flyer(3), Flyer(4)};
	Slots(strat, Kind::Compact, AirF(), NoRank, s);
	KT1_CHECK(at(s, 1, 0, 0) && at(s, 2, 0, 0));
}

KT1_CASE("FRM-AIR-TIERS", "MO4: within a kind of aircraft the highest tier flies first (PARITY: lua/formations.lua:302-310)") {
	std::vector<Member> m{Flyer(1), Flyer(2), Flyer(3)};
	m[0].tier = 1;
	m[1].tier = 3;
	m[2].tier = 2;
	std::vector<Slot> s;
	Slots(m, Kind::Line, AirF(), NoRank, s);
	KT1_CHECK_EQ(s.size(), size_t(3));
	KT1_CHECK(s[0].id == 2 && s[1].id == 3 && s[2].id == 1);
}

KT1_CASE("FRM-AIR-STRAT-ASSIGN", "03-032: a mixed compact group preserves the bomber apex after assignment") {
	std::vector<Member> members{Flyer(1, 4, 1, true), Flyer(2), Flyer(3)};
	members[0].x = -100;
	Plan plan;
	MakePlan(members, {0, 0, 0, 1, 1, 8}, AirF(), NoRank, plan);
	const Slot* apex = Find(plan.slots, 1);
	KT1_CHECK(apex && apex->across == 0 && apex->behind == 0);
}

KT1_CASE("FRM-AIR-MEDIAN", "MO4: the step is the median footprint's, over the bombers too; most of the group large: theirs (PARITY: categorizeUnits.lua:237-242, 281-299)") {
	// one bomber of footprint 4 with four small fliers: 3.1, not the bomber's. Three of them with two small ones: max(5.28, 6.1) = 6.1
	std::vector<Member> few{Flyer(1, 4, 4, true), Flyer(2), Flyer(3), Flyer(4), Flyer(5)};
	std::vector<Member> most{Flyer(1, 4, 4, true), Flyer(2, 4, 4, true), Flyer(3, 4, 4, true), Flyer(4), Flyer(5)};
	std::vector<Slot> s;
	for (const Kind kind: {Kind::Line, Kind::Compact}) {
		KT1_CHECK(Near(Slots(few, kind, AirF(), NoRank, s), static_cast<Num>(3.1)));
		KT1_CHECK(Near(Slots(most, kind, AirF(), NoRank, s), static_cast<Num>(6.1)));
	}
}
