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

KT1_CASE("FRM-AIR-LARGE", "GetLargeAirPositions (Line, 9 footprint-1 + 2 footprint-6 fliers): the large pair mirrored off-centre, no slot shared") {
	// The two large ones do not widen the step: median footprint 1, so 3.1, and footprint 6 is cell ceil(6/3.1) = 2.
	// The pair takes the first wide row's off-centre points (pos 1, col 3 / its mirror, len 1): across -/+2.55 * 3.1 = 7.905,
	// behind 0.87 * 3.1; the small nine fill the chevrons clear of them.
	std::vector<Member> m;
	for (UnitId id = 1; id <= 9; ++id) m.push_back(Flyer(id));
	m.push_back(Flyer(10, 4, 6));
	m.push_back(Flyer(11, 4, 6));
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, AirF(), NoRank, s), static_cast<Num>(3.1));
	KT1_CHECK_EQ(s.size(), size_t(11));
	const Slot* a = Find(s, 10);
	const Slot* b = Find(s, 11);
	KT1_CHECK(a != nullptr && b != nullptr);
	KT1_CHECK(Near(a->across, -b->across) && Near(a->behind, b->behind));
	KT1_CHECK(Near(std::fabs(a->across), static_cast<Num>(7.905)));
	Plan plan;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, AirF(), NoRank, plan);
	const Slot* left = Find(plan.slots, 10);
	const Slot* right = Find(plan.slots, 11);
	KT1_CHECK(left && right && Near(left->across, -right->across) && Near(std::fabs(left->across), static_cast<Num>(7.905)));
	for (size_t i = 0; i < s.size(); ++i)
		for (size_t j = i + 1; j < s.size(); ++j)
			KT1_CHECK(!(Near(s[i].across, s[j].across) && Near(s[i].behind, s[j].behind)));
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
