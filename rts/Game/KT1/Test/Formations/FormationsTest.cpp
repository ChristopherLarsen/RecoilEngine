/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (LUA-FREE S15): the layout (gamedata/frm_layout.lua), the hold (frm_formations.lua) and the
// guard rings (frm_guard.lua, frm_guard_rings.lua). Each expected value is worked by hand from the Lua named in the case
// text; the working is in the comment above the checks.

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "Game/KT1/Core/Formations/BlockRows.h"
#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Formations/GuardRings.h"
#include "Game/KT1/Core/Orders/QueueRemoval.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;

namespace {

// frm_values.lua fixture SF-FRM-1 / SF-FRM-3: spacing_extra 3, rank_gap false, block_width 3, single_kind_rank_max 5
LayoutValues Sf1() {
	LayoutValues F;
	F.spacingExtra = 3;
	F.blockWidth = 3;
	F.singleKindRankMax = 5;
	return F;
}
// SF-FRM-1 rank_width: n <= 5: n; 6 to 14: 7; else 9
int32_t Sf1Width(int32_t n) {
	const int32_t w = n <= 5 ? n : (n <= 14 ? 7 : 9);
	return w < n ? w : n;   // V.rankWidth function form: math.min(n, t(n))
}

Member Unit(UnitId id, Role role, int32_t def, Num x = 0, Num z = 0) {
	Member m;
	m.id = id;
	m.role = role;
	m.def = def;
	m.footprint = 1;
	m.speed = 50;
	m.x = x;
	m.z = z;
	return m;
}

std::vector<Member> WithCats(std::vector<Member> v) {
	for (Member& m: v) m.cat = CategoryOf(m);
	return v;
}

// FRM-001 v10 fixture: 5 front (1-5), 2 shield (6-7), 2 anti-air (8-9), 1 intel (10), 2 artillery (11-12)
std::vector<Member> MixedMembers() {
	std::vector<Member> m;
	for (UnitId id = 1; id <= 5; ++id) m.push_back(Unit(id, Role::Front, 1));
	for (UnitId id = 6; id <= 9; ++id) {
		Member u = Unit(id, Role::Support, id <= 7 ? 2 : 3);
		if (id <= 7) u.shield = true;
		else u.antiAir = true;
		m.push_back(u);
	}
	Member intel = Unit(10, Role::Support, 4);
	intel.intel = true;
	m.push_back(intel);
	m.push_back(Unit(11, Role::Artillery, 5));
	m.push_back(Unit(12, Role::Artillery, 5));
	return WithCats(m);
}

const Slot* Find(const std::vector<Slot>& s, UnitId id) {
	for (const Slot& x: s)
		if (x.id == id) return &x;
	return nullptr;
}

} // namespace

KT1_CASE("FRM-CORE-FACING", "L.Facing: a unit vector; no direction or an infinite one faces +z") {
	Num x = 0, z = 0;
	Facing(3, 4, x, z);   // l = 5: 3/5, 4/5
	KT1_CHECK_EQ(x, static_cast<Num>(3) / 5);
	KT1_CHECK_EQ(z, static_cast<Num>(4) / 5);
	Facing(0, 0, x, z);
	KT1_CHECK(x == 0 && z == 1);
	Facing(static_cast<Num>(1e-7), 0, x, z);   // l <= 1e-6
	KT1_CHECK(x == 0 && z == 1);
	KT1_CHECK(KindOf(1) == Kind::Compact && KindOf(0) == Kind::Line && KindOf(7) == Kind::Line);
	KT1_CHECK(Travel(false, 0) && !Travel(true, 0) && Travel(true, 1));
}

KT1_CASE("FRM-CORE-RANKWIDTH", "V.rankWidth table form: below, between (rounded half up) and past the table") {
	const std::vector<RankPoint> t = {{5, 5}, {15, 9}};
	KT1_CHECK_EQ(RankWidthTable(t, 3), 3);    // min(3, 5)
	KT1_CHECK_EQ(RankWidthTable(t, 10), 7);   // floor(5 + 4 * 5 / 10 + 0.5) = floor(7.5)
	KT1_CHECK_EQ(RankWidthTable(t, 25), 13);  // floor(9 + 4 * 10 / 10 + 0.5) = floor(13.5)
}

KT1_CASE("FRM-CORE-LINE", "FRM-001 v4 on SF-FRM-1: 8 direct-fire units, rank of 7 a slot (4) apart, the eighth behind; assignment by position") {
	// slot = footprint 1 + spacing_extra 3 = 4; W = 7: across (i - 4) * 4 = -12..12; the 8th: rank 1 at gap = slot = 4, across 0.
	// Units id 1..8 at x = 100 + (9 - id) * 16: a = (x - 100) * rx with rx = 1 (facing +z), so id 8 is leftmost. Front-cat slots
	// sorted (across, behind): -12,-8,-4,(0,0),(0,4),4,8,12 -> ids 8,7,6,5,4,3,2,1. World: x = 100 + across * 8, z = 200 - behind * 8.
	std::vector<Member> m;
	for (UnitId id = 1; id <= 8; ++id) m.push_back(Unit(id, Role::Front, 7, 100 + static_cast<Num>(9 - id) * 16, 150));
	Plan p;
	MakePlan(m, {100, 200, 0, 1, 0, 8}, Sf1(), Sf1Width, p);
	KT1_CHECK(p.kind == Kind::Line && p.slot == 4 && p.rx == 1 && p.rz == 0);
	KT1_CHECK_EQ(p.slots.size(), size_t(8));
	KT1_CHECK(p.slots[0].id == 1 && p.slots[0].x == 196 && p.slots[0].z == 200 && p.slots[0].front);
	KT1_CHECK(p.slots[3].id == 4 && p.slots[3].x == 100 && p.slots[3].z == 168 && !p.slots[3].front);
	KT1_CHECK(p.slots[4].id == 5 && p.slots[4].x == 100 && p.slots[4].z == 200);
	KT1_CHECK(p.slots[7].id == 8 && p.slots[7].x == 4 && p.slots[7].z == 200);
}

KT1_CASE("FRM-CORE-ORDERFREE", "L.Plan: the input order and a repeated unit change nothing (ties on the unit id)") {
	std::vector<Member> a, b;
	for (UnitId id = 1; id <= 6; ++id) a.push_back(Unit(id, id % 2 ? Role::Front : Role::Support, id, 50, 50));   // all on one point: ties
	for (UnitId id = 6; id >= 1; --id) b.push_back(a[static_cast<size_t>(id - 1)]);
	b.push_back(a[2]);
	Plan pa, pb;
	MakePlan(a, {0, 0, 1, 0, 0, 8}, Sf1(), Sf1Width, pa);
	MakePlan(b, {0, 0, 1, 0, 0, 8}, Sf1(), Sf1Width, pb);
	KT1_CHECK(pa.slots == pb.slots);
	KT1_CHECK_EQ(pb.slots.size(), size_t(6));
}

KT1_CASE("FRM-CORE-ARTILLERY", "FRM-002 v2 R2: artillery at one end of the front, then the centre behind, then the other end") {
	// 3 front (ids 1-3), 3 artillery (4-6), W = 7: front [4,1,2,3,6], across (i - 3) * 4 = -8,-4,0,4,8; 5 behind at (0, 4)
	std::vector<Member> m = WithCats({Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Front, 1),
	                                  Unit(4, Role::Artillery, 2), Unit(5, Role::Artillery, 2), Unit(6, Role::Artillery, 2)});
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, Sf1(), Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(6));
	KT1_CHECK(s[0].id == 4 && s[0].across == -8 && s[0].behind == 0);
	KT1_CHECK(s[1].id == 1 && s[1].across == -4);
	KT1_CHECK(s[4].id == 6 && s[4].across == 8);
	KT1_CHECK(s[5].id == 5 && s[5].across == 0 && s[5].behind == 4);
}

KT1_CASE("FRM-CORE-SINGLE", "FRM-001 v4 R8: one kind, not direct fire, up to single_kind_rank_max: one rank") {
	// 4 artillery of def 9: across (i - 2.5) * 4 = -6, -2, 2, 6, all at behind 0
	std::vector<Member> m = WithCats({Unit(1, Role::Artillery, 9), Unit(2, Role::Artillery, 9), Unit(3, Role::Artillery, 9),
	                                  Unit(4, Role::Artillery, 9)});
	std::vector<Slot> s;
	Slots(m, Kind::Line, Sf1(), Sf1Width, s);
	KT1_CHECK_EQ(s.size(), size_t(4));
	KT1_CHECK(s[0].across == -6 && s[1].across == -2 && s[2].across == 2 && s[3].across == 6);
	KT1_CHECK(s[0].behind == 0 && s[3].behind == 0);
}

KT1_CASE("FRM-CORE-BEHIND", "FRM-002 v2 R3: ranks behind fill from the centre out (ties: the lower position)") {
	// front [1]; supports 2..5 behind, k = 4, centre 2.5: positions by distance 2,3,1,4 take 2,3,4,5 -> position 1 (-6): 4,
	// 2 (-2): 2, 3 (2): 3, 4 (6): 5; depth gap = 4
	std::vector<Member> m = WithCats({Unit(1, Role::Front, 1), Unit(2, Role::Support, 2), Unit(3, Role::Support, 3),
	                                  Unit(4, Role::Support, 4), Unit(5, Role::Support, 5)});
	std::vector<Slot> s;
	Slots(m, Kind::Line, Sf1(), Sf1Width, s);
	KT1_CHECK(Find(s, 1)->across == 0 && Find(s, 1)->behind == 0);
	KT1_CHECK(Find(s, 4)->across == -6 && Find(s, 2)->across == -2 && Find(s, 3)->across == 2 && Find(s, 5)->across == 6);
	KT1_CHECK(Find(s, 5)->behind == 4);
}

KT1_CASE("FRM-CORE-COMPACT", "FRM-003 v1 R2 on SF-FRM-3: rows of block_width 3, a slot apart, centred") {
	// 5 units: row 0 across (i - 2) * 4 = -4, 0, 4; row 1 across (i - 1.5) * 4 = -2, 2 at behind 4
	std::vector<Member> m = WithCats({Unit(1, Role::Support, 1), Unit(2, Role::Support, 2), Unit(3, Role::Support, 3),
	                                  Unit(4, Role::Support, 4), Unit(5, Role::Support, 5)});
	std::vector<Slot> s;
	Slots(m, Kind::Compact, Sf1(), Sf1Width, s);
	KT1_CHECK(s[0].across == -4 && s[1].across == 0 && s[2].across == 4 && s[2].behind == 0);
	KT1_CHECK(s[3].across == -2 && s[4].across == 2 && s[4].behind == 4);
}

KT1_CASE("FRM-CORE-ROW", "PTH-006 v5: four land units of one footprint end in one row; the step interpolated by footprint") {
	// steps {1: 4, 5: 10}, footprint 3: 4 + 6 * 2 / 4 = 7; slot_x -1.5, -0.5, 0.5, 1.5 -> -10.5, -3.5, 3.5, 10.5
	LayoutValues F = Sf1();
	F.hasRow = true;
	F.rowSlotX = {static_cast<Num>(-1.5), static_cast<Num>(-0.5), static_cast<Num>(0.5), static_cast<Num>(1.5)};
	F.rowSteps = {{1, 4}, {5, 10}};
	std::vector<Member> m = WithCats({Unit(1, Role::Support, 1), Unit(2, Role::Artillery, 2), Unit(3, Role::Front, 3), Unit(4, Role::Support, 4)});
	for (Member& u: m) u.footprint = 3;
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, F, Sf1Width, s), static_cast<Num>(7));
	KT1_CHECK(s[0].across == static_cast<Num>(-10.5) && s[1].across == static_cast<Num>(-3.5) && s[3].across == static_cast<Num>(10.5));
	KT1_CHECK(s[0].cat == Category::Front && m[1].cat == Category::Front);
	m[3].footprint = 2;   // mixed sizes: not the row (slot back to 3 + 3 = 6)
	KT1_CHECK_EQ(Slots(m, Kind::Line, F, Sf1Width, s), static_cast<Num>(6));
}

KT1_CASE("FRM-CORE-BLOCK", "PTH-006 v7 R6, R7: the land block's width by area, the naval step and half-row line break") {
	// land: 6 units F 1, step = RowStep 4, across = ceil(2.25 / 4) = 1, area 6: row {4, 2} no, {-1, 5} yes -> width 5, gap 4
	LayoutValues F = Sf1();
	F.hasBlocks = true;
	F.separation = static_cast<Num>(2.25);
	F.hasLand = true;
	F.landSteps = {{1, 4}, {5, 10}};
	F.landA = {{4, 2}, {-1, 5}};
	F.landB = {{-1, 3}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) m.push_back(Unit(id, Role::Front, 1));
	Block b;
	KT1_CHECK(BlockOf(m, Kind::Line, F, b) && b.step == 4 && b.width == 5 && b.gap == 4);
	std::vector<Member> c = WithCats(m);
	std::vector<Slot> s;
	Slots(c, Kind::Line, F, Sf1Width, s);
	KT1_CHECK(Find(s, 6)->behind == 4 && Find(s, 5)->behind == 0);   // W = min(6, 5)
	// naval: F 2, step = max(1.75 * 2, 2 + 4) = 6, gap = 6 * (1 + 0.5) = 9
	F.hasNaval = true;
	F.navalStepFraction = static_cast<Num>(1.75);
	F.navalStepAbsolute = 4;
	F.navalLineBreak = static_cast<Num>(0.5);
	F.navalA = {{-1, -1, 4, 2}};
	for (Member& u: m) { u.water = true; u.footprint = 2; }
	KT1_CHECK(BlockOf(m, Kind::Line, F, b) && b.step == 6 && b.gap == 9 && b.width == 4);
	m[0].fly = true;
	KT1_CHECK(!BlockOf(m, Kind::Line, F, b));
}

KT1_CASE("FRM-CORE-TYPEOF", "FRM-001 v10: by layer; only a flier counts as air, every other unit as surface") {
	KT1_CHECK(TypeOf(std::vector<Member>{}) == FormationType::Surface);
	std::vector<Member> land = {Unit(1, Role::Front, 1), Unit(2, Role::Front, 1)};
	KT1_CHECK(TypeOf(land) == FormationType::Surface);
	std::vector<Member> water = land;
	for (Member& m: water) m.water = true;
	KT1_CHECK(TypeOf(water) == FormationType::Surface);
	std::vector<Member> landWater = {land[0], water[1]};
	KT1_CHECK(TypeOf(landWater) == FormationType::Surface);
	std::vector<Member> fly = land;
	for (Member& m: fly) m.fly = true;
	KT1_CHECK(TypeOf(fly) == FormationType::Air);
	std::vector<Member> flyLand = {land[0], fly[1]};
	KT1_CHECK(TypeOf(flyLand) == FormationType::Mixed);
	std::vector<Member> flyWater = {water[0], fly[1]};
	KT1_CHECK(TypeOf(flyWater) == FormationType::Mixed);
}

KT1_CASE("FRM-CORE-TYPEOF-PLAN", "FRM-001 v10: MakePlan carries the type of the deduped members, one slot a member") {
	const Member land = Unit(1, Role::Front, 1);
	Member fly = Unit(2, Role::Front, 2);
	fly.fly = true;
	const std::vector<Member> mixed = {land, fly};
	Plan p;
	MakePlan(mixed, {100, 200, 0, 1, 0, 8}, Sf1(), Sf1Width, p);
	KT1_CHECK(p.type == FormationType::Mixed);
	KT1_CHECK_EQ(p.slots.size(), size_t(2));
	const std::vector<Member> reversed = {fly, land};
	Plan q;
	MakePlan(reversed, {100, 200, 0, 1, 0, 8}, Sf1(), Sf1Width, q);
	KT1_CHECK(q.type == FormationType::Mixed);
	KT1_CHECK_EQ(q.slots.size(), size_t(2));
}

KT1_CASE("FRM-CORE-TYPEOF-BLOCK", "FRM-001 v10 with PTH-006 v7: no air block table; pure land and pure water keep theirs, fliers and mixed land+water have none") {
	LayoutValues F = Sf1();
	F.hasBlocks = true;
	F.separation = static_cast<Num>(2.25);
	F.hasLand = true;
	F.landSteps = {{1, 4}, {5, 10}};
	F.landA = {{4, 2}, {-1, 5}};
	F.landB = {{-1, 3}};
	F.hasNaval = true;
	F.navalStepFraction = static_cast<Num>(1.75);
	F.navalStepAbsolute = 4;
	F.navalLineBreak = static_cast<Num>(0.5);
	F.navalA = {{-1, -1, 4, 2}};
	Block b;
	std::vector<Member> land = {Unit(1, Role::Front, 1), Unit(2, Role::Front, 1)};
	KT1_CHECK(BlockOf(land, Kind::Line, F, b));
	std::vector<Member> water = land;
	for (Member& m: water) { m.water = true; m.footprint = 2; }
	KT1_CHECK(BlockOf(water, Kind::Line, F, b));
	std::vector<Member> fly = land;
	for (Member& m: fly) m.fly = true;
	KT1_CHECK(!BlockOf(fly, Kind::Line, F, b));
	const std::vector<Member> mixed = {land[0], water[1]};
	KT1_CHECK(!BlockOf(mixed, Kind::Line, F, b));
}

KT1_CASE("FRM-CORE-SHAPE", "L.Shape and L.Slowest: the pick wins; direct fire or one kind is a line; mixed support a block") {
	std::vector<Member> m = {Unit(1, Role::Support, 3), Unit(2, Role::Support, 3)};
	KT1_CHECK(Shape(m, 1) == Kind::Compact && Shape(m, -1) == Kind::Line);
	m[1].def = 4;
	KT1_CHECK(Shape(m, -1) == Kind::Compact);
	m[1].role = Role::Front;
	KT1_CHECK(Shape(m, -1) == Kind::Line);
	m[0].speed = 30;
	KT1_CHECK_EQ(Slowest(m), static_cast<Num>(30));
	m[0].speed = 0;
	m[1].speed = 0;
	KT1_CHECK_EQ(Slowest(m), static_cast<Num>(0));
}

KT1_CASE("FRM-CORE-KEY", "L.Key: destination to the elmo, facing to a thousandth; shift splits") {
	// x 100.4 -> 100, z 199.6 -> 200, facing (3, 4) -> (600, 800), kind 1, travel absent -> 1, order 10
	FormationParams p;
	p.x = static_cast<Num>(100.4);
	p.z = static_cast<Num>(199.6);
	p.fx = 3;
	p.fz = 4;
	p.kind = 1;
	p.order = 10;
	const BatchKey k = KeyOf(2, p, false);
	KT1_CHECK(k.x == 100 && k.z == 200 && k.fx == 600 && k.fz == 800 && k.kind == 1 && k.travel == 1 && k.order == 10);
	p.x = static_cast<Num>(100.45);
	KT1_CHECK(KeyOf(2, p, false) == k);
	KT1_CHECK(!(KeyOf(2, p, true) == k));
}

KT1_CASE("FRM-CORE-PENDING", "11-017: replacement before dispatch detaches one member from every previous waypoint") {
	const std::vector<float> a{100, 0, 200, 3, 4, 1, 0, 10};
	const std::vector<float> b{300, 0, 400, 1, 0, 0, 1, 15};
	State s;
	for (UnitId id: {7, 1, 4}) {
		s.QueueFormation(id, 2, false, a);
		s.QueueFormation(id, 2, true, b);
	}
	s.QueueFormation(1, 2, false, b);
	KT1_CHECK_EQ(s.batches.size(), size_t(3));
	const std::vector<UnitId> remaining{7, 4};
	KT1_CHECK(s.batches[0].units == remaining && s.batches[1].units == remaining);
	KT1_CHECK(s.batches[1].shift && !s.batches[2].shift && s.batches[2].units == std::vector<UnitId>{1});
	const FormationParams p = s.batches[2].Params();
	KT1_CHECK(p.x == 300 && p.z == 400 && p.fx == 1 && p.fz == 0 && p.kind == 0 && p.hasTravel && p.travel == 1 && p.order == 15);
	// A stop, destruction or hostile transfer must leave no request for the removed unit.
	for (UnitId id: {1, 7}) s.CancelPending(id);
	KT1_CHECK_EQ(s.batches.size(), size_t(2));
	for (const Batch& batch: s.batches) KT1_CHECK(batch.units == std::vector<UnitId>{4});
	s.CancelPending(4);
	KT1_CHECK(s.batches.empty());
}

KT1_CASE("FRM-CORE-SPREAD", "group orders spread over steps start whole, in their order, and one at least") {
	State s;
	UnitId id = 0;
	for (int n: {100, 250, 300, 10}) {
		for (int i = 0; i < n; ++i) s.QueueFormation(++id, 0, false, {static_cast<float>(n), 0, 0, 0, 1, 0});
	}
	KT1_CHECK(s.BatchesDue(0) == 4 && s.BatchesDue(10000) == 4);
	KT1_CHECK(s.BatchesDue(1) == 1 && s.BatchesDue(349) == 1 && s.BatchesDue(350) == 2 && s.BatchesDue(650) == 3);
	s.QueueFormation(1, 0, true, {7, 0, 0, 0, 1, 0});   // a second leg: the last in line, so all before it start too
	KT1_CHECK(s.TakeFor(id + 1).empty() && s.batches.size() == 5);
	const std::vector<Batch> own = s.TakeFor(1);        // its two legs start; the other groups wait on
	KT1_CHECK(own.size() == 2 && own[0].Params().x == 100 && own[1].Params().x == 7 && s.batches.size() == 3 && s.batches[0].Params().x == 250);
	const std::vector<Batch> first = s.TakeFirst(1);
	KT1_CHECK(first.size() == 1 && first[0].Params().x == 250 && s.batches.size() == 2);
	KT1_CHECK(State().BatchesDue(5) == 0);
}

namespace {
// ten units of one order, laid: unit n goes to x = 100 n
State LaidGroup(int32_t& group) {
	State s;
	for (UnitId id = 1; id <= 10; ++id) s.QueueFormation(id, 0, false, {50, 0, 0, 0, 1, 0});
	group = s.NewGroup(0, 1);
	Batch& b = s.batches[0];
	b.laid = true;
	b.facts.count = 10;
	for (UnitId id = 1; id <= 10; ++id) {
		Planned p;
		p.slot.id = id;
		p.group = group;
		p.x = static_cast<float>(100 * id);
		b.plan.push_back(p);
	}
	return s;
}
} // namespace
KT1_CASE("FRM-CORE-SPLIT", "one large group gets its places over several steps: each unit once, in a fixed order, with what is queued behind it") {
	KT1_CHECK(!SpreadSplits(0) && !SpreadSplits(400) && !SpreadSplits(10000) && SpreadSplits(10400));
	KT1_CHECK(SpreadUnits(400) == 400 && SpreadUnits(10000) == 10000 && SpreadUnits(10400) == 400);
	int32_t group = 0;
	State s = LaidGroup(group);
	const auto later = [](UnitId id, int32_t cmd) { Later o; o.unit = id; o.cmd = cmd; return o; };
	KT1_CHECK(s.Defer(later(3, 16)) && s.Defer(later(9, 16)) && s.Defer(later(3, 20)));
	const Batch one = s.TakeChunk(4);                                   // 1 and 2; with its two queued orders 3 makes five
	KT1_CHECK(one.laid && one.units == (std::vector<UnitId>{1, 2}) && one.plan.size() == 2 && one.after.empty() && one.facts.count == 10);
	KT1_CHECK(s.batches.size() == 1 && s.batches[0].units.size() == 8 && !s.Defer(later(1, 16)) && s.Starting(group));   // 1 is under way: its next order goes straight to it
	s.CancelPending(5);                                                 // a new order to 5: it gets no place
	const Batch two = s.TakeChunk(5);
	KT1_CHECK(two.units == (std::vector<UnitId>{3, 4, 6}));
	KT1_CHECK(two.after.size() == 2 && two.after[0].cmd == 16 && two.after[1].cmd == 20 && two.plan[0].x == 300);
	std::vector<UnitId> rest;
	while (!s.batches.empty()) {
		const Batch b = s.TakeChunk(1);
		KT1_CHECK(b.units.size() == 1);
		rest.push_back(b.units[0]);
		KT1_CHECK(b.after.size() == (b.units[0] == 9 ? 1u : 0u));
	}
	KT1_CHECK(rest == (std::vector<UnitId>{7, 8, 9, 10}) && !s.Starting(group));
}
KT1_CASE("FRM-CORE-SPLIT-ORDERS", "while a large group starts, a new order for the same place is a group of its own, and the group stays") {
	int32_t group = 0;
	State s = LaidGroup(group);
	s.TakeChunk(4);
	s.QueueFormation(2, 0, false, {50, 0, 0, 0, 1, 0});                 // the same click again, by one under way and by one that waits
	s.QueueFormation(7, 0, false, {50, 0, 0, 0, 1, 0});
	KT1_CHECK(s.batches.size() == 2 && !s.batches[0].Has(7) && !s.batches[1].laid && s.batches[1].units == (std::vector<UnitId>{2, 7}));
	KT1_CHECK(s.TakeFor(7).size() == 1 && s.batches.size() == 1);
	s.groups[group].ids = {1};                                          // its only unit so far is lost: the others still need the group
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.count(group) == 1);
	for (UnitId id = 5; id <= 10; ++id) s.CancelPending(id);
	s.DropEmptyGroups();
	KT1_CHECK(s.batches.empty() && s.groups.empty());
}
KT1_CASE("FRM-CORE-SPLIT-POSE", "a group moved on in steps keeps its places; the old group stands until each unit's turn") {
	State s;
	const int32_t g = s.NewGroup(0, 1, {}, 0, 2);
	s.groups[g].ids = {1, 2};
	s.leads[g].form = true;
	s.leads[g].priority = {{1, 5}, {2, 3}};
	for (UnitId id: {1, 2}) {
		s.held[id].group = g;
		s.held[id].x = static_cast<float>(id);
	}
	const int32_t n = s.CopyGroupPose(g, 40, 50, 0, 1);
	s.LeadCopy(n, {1, 2});
	KT1_CHECK(n == g + 1 && s.groups[n].cx == 40 && s.groups[n].leader == 2 && s.groups[n].ids.empty() && s.leads[n].priority.size() == 2 && !s.leads[n].arrived);
	KT1_CHECK(s.groups[g].cx == 0 && s.groups[g].ids.size() == 2 && s.held[1].x == 1);
	KT1_CHECK(s.CopyGroupPose(g, 40, 50, 0, -1) == 0 && s.CopyGroupPose(99, 40, 50, 0, 1) == 0);   // about face: a new plan
}
KT1_CASE("FRM-CORE-SPLIT-LEADER", "a group that starts in steps has a living leader of its own from the first one on") {
	State s;
	const int32_t ground = s.NewGroup(0, 1, {}, 0, 7), g = s.NewGroup(0, 1, {}, 0, 7, Layer::Air);
	s.leads[ground].form = s.leads[g].form = s.leads[g].arrived = true;
	s.leads[g].follows = ground;                                        // it flew over the ground group, whose leader 7 it had
	s.leads[g].priority = {{1, 3}, {2, 5}, {3, 4}};
	const int32_t n = s.CopyGroupPose(g, 40, 50, 0, 1);
	s.LeadCopy(n, {1, 2, 3});
	KT1_CHECK(s.groups[n].leader == 2 && s.leads[n].follows == 0);
	s.LeadCopy(n, {1, 3});                                              // 2 is dead or not ordered on
	KT1_CHECK(s.groups[n].leader == 3);
	s.leads[n].form = true;
	bool lost = false;
	const auto living = [&lost](UnitId id) { return id != 3 || !lost; };
	s.LeadStarted(n, living);                                           // nobody has a place yet: the planned one stays
	KT1_CHECK(s.groups[n].leader == 3);
	s.held[3].group = s.held[1].group = n;
	s.LeadStarted(n, living);
	KT1_CHECK(s.groups[n].leader == 3);
	lost = true;                                                        // between two steps
	s.LeadStarted(n, living);
	KT1_CHECK(s.groups[n].leader == 1);
}
namespace {
// a laid order of `size` units in one group, from unit `from` on; its first unit leads
void AddLaid(State& s, UnitId from, int32_t size, int32_t team = 0) {
	Batch b{team, false, {static_cast<float>(from), 0, 0, 0, 1, 0}, {}};
	const int32_t group = s.NewGroup(0, 1, {}, 0, from);
	b.laid = true;
	for (UnitId id = from; id < from + size; ++id) {
		Planned p;
		p.slot.id = id;
		p.group = group;
		b.units.push_back(id);
		b.plan.push_back(p);
	}
	s.batches.push_back(std::move(b));
}
} // namespace
KT1_CASE("FRM-CORE-HALVES", "a big order starts half and half: every other unit of one group, and evenly over many small ones") {
	KT1_CHECK(SpreadHalvesOver(0) == 0 && SpreadHalvesOver(400) == 0 && SpreadHalvesOver(20000) == 0 && SpreadHalvesOver(20400) == 400);
	KT1_CHECK(!SpreadSplits(20400) && SpreadSplits(20000) && SpreadUnits(20000) == 10000);
	State s;
	AddLaid(s, 1, 9);
	const auto later = [](UnitId id, int32_t cmd) { Later o; o.unit = id; o.cmd = cmd; return o; };
	KT1_CHECK(s.Defer(later(2, 16)) && s.Defer(later(3, 16)));
	const int32_t group = s.batches[0].plan[0].group;
	Halves one;
	const Batch now = s.TakeHalf(0, one);
	KT1_CHECK(now.laid && now.units == (std::vector<UnitId>{1, 3, 5, 7, 9}) && now.plan.size() == 5 && now.after.size() == 1 && now.after[0].unit == 3);
	KT1_CHECK(s.batches[0].units == (std::vector<UnitId>{2, 4, 6, 8}) && s.batches[0].plan.size() == 4 && s.batches[0].after.size() == 1);
	KT1_CHECK(s.Starting(group) && !s.batches[0].Has(1));                // the next step gives all that is left

	for (const int32_t size : {1, 2, 3, 100}) {                          // 40 groups of this size are one order
		State many;
		Halves halves;
		size_t at = 0, starts = 0;
		for (int32_t g = 0; g < 40; ++g) {
			AddLaid(many, 1 + g * size, size);
			const size_t before = many.batches.size();
			const Batch b = many.TakeHalf(at, halves);
			starts += b.units.size();
			if (many.batches.size() == before) ++at;                     // some of it waits
			KT1_CHECK(size == 1 || b.Has(1 + g * size));                 // its leader starts first
			KT1_CHECK(size < 100 || (b.units.size() >= 49 && b.units.size() <= 51));
		}
		const size_t all = static_cast<size_t>(40 * size);
		KT1_CHECK(starts == halves.now && halves.now + halves.later == all && halves.now >= halves.later && halves.now - halves.later <= 1);
	}
}
KT1_CASE("FRM-CORE-HALVES-ORDERS", "a unit with two orders in the step gets them in their order, and one that left the first half's rest gets no place") {
	State s;
	AddLaid(s, 1, 4);
	Halves halves;
	KT1_CHECK(s.TakeHalf(0, halves).units == (std::vector<UnitId>{1, 3}));
	AddLaid(s, 2, 2);                                                    // the next leg of 2 and 3, 2 leading: 2 still waits for its first
	KT1_CHECK(s.TakeHalf(1, halves).units == (std::vector<UnitId>{3}) && s.batches.size() == 2 && s.batches[1].units == (std::vector<UnitId>{2}));
	KT1_CHECK(halves.now == 2 && halves.later == 2);
	s.CancelPending(2);                                                  // a new order to 2 replaces both
	KT1_CHECK(s.batches.size() == 1 && s.batches[0].units == (std::vector<UnitId>{4}));
}
KT1_CASE("FRM-CORE-LATER", "an order queued behind a waiting group waits with it, in the unit's own order of orders") {
	State s;
	const auto form = [&s](UnitId id, float x, bool shift) { s.QueueFormation(id, 0, shift, {x, 0, 0, 0, 1, 0}); };
	const auto later = [](UnitId id, int32_t cmd) { Later o; o.unit = id; o.cmd = cmd; return o; };
	for (UnitId id: {1, 2}) form(id, 10, false);
	for (UnitId id: {3, 4}) form(id, 20, false);
	KT1_CHECK(s.Defer(later(1, 20)) && s.Defer(later(2, 20)) && !s.Defer(later(9, 20)));
	KT1_CHECK(s.batches[0].after.size() == 2 && s.batches[1].after.empty());      // nobody else is started or moved
	form(1, 10, true);                                                             // the same place again, after the attack: not the same leg
	KT1_CHECK(s.batches.size() == 3 && s.batches[2].shift && s.batches[2].units == std::vector<UnitId>{1});
	s.Defer(later(1, 16));
	KT1_CHECK(s.batches[2].after.size() == 1 && s.batches[2].after[0].cmd == 16);
	KT1_CHECK(s.BatchesDue(4) == 1 && s.BatchesDue(5) == 1 && s.BatchesDue(6) == 2);  // the queued orders count: 2 + 2, 2, 1 + 1
	form(3, 10, true);                                                             // 3 joins the leg of 1, so 1's first group goes with it
	State all = s;
	const std::vector<Batch> out = all.TakeFor(4);
	KT1_CHECK(out.size() == 1 && out[0].Params().x == 20 && all.batches.size() == 2);
	KT1_CHECK(State(s).TakeFor(3).size() == 3);
	s.CancelPending(1);                                                            // a new order: its queued ones go too
	KT1_CHECK(s.batches[0].after.size() == 1 && s.batches[0].after[0].unit == 2 && s.batches[2].after.empty());
	KT1_CHECK(s.batches[0].Orders() == 2);
}

KT1_CASE("FRM-CORE-CHOSEN", "a chosen order that replaces the queue ends the wait for a group order; a toggle and an automatic order do not") {
	State s;
	ChosenOrder c;
	for (UnitId id: {1, 2, 3}) s.QueueFormation(id, 0, false, {50, 0, 0, 0, 1, 0});
	const auto replaced = [&](UnitId id) { if (c.Replaces(id)) s.CancelPending(id); };
	c.Given(1, true);      // a dock: chosen, and it replaces the queue
	replaced(1);
	KT1_CHECK(s.batches.size() == 1 && s.batches[0].units == (std::vector<UnitId>{2, 3}));
	c.Given(2, true);      // a toggle: replaces nothing; the automatic order after it is not chosen
	c.Given(2, false);
	replaced(2);
	c.Given(3, true);      // another unit's queue
	replaced(2);
	KT1_CHECK(s.batches[0].units == (std::vector<UnitId>{2, 3}));
	replaced(3);
	replaced(3);           // counts once
	KT1_CHECK(s.batches[0].units == std::vector<UnitId>{2} && !ChosenOrder().Replaces(-1));
}

KT1_CASE("FRM-CORE-RETURN", "11-017: a shift-queued return to the same formation follows the intervening order") {
	State s;
	for (UnitId id: {9, 3}) {
		for (float x: {100.0f, 200.0f, 100.0f}) s.QueueFormation(id, 0, true, {x, 0, 0, 0, 1, 0});
	}
	KT1_CHECK_EQ(s.batches.size(), size_t(3));
	const std::vector<UnitId> pair{9, 3};
	for (const Batch& batch: s.batches) KT1_CHECK(batch.units == pair && !batch.Params().hasTravel);
	KT1_CHECK(s.batches[0].Params().x == 100 && s.batches[1].Params().x == 200 && s.batches[2].Params().x == 100);
}

KT1_CASE("FRM-CORE-LAYERS", "FRM-002 v2: ground and air plan apart; each layer's slowest and its leader, the last pairing") {
	// ground Front 1 (30), 2 (40); air Support 3 (120, fly), 4 (100, fly); all at the origin. On SF-FRM-1 (slot 4)
	// the ground layer is one rank of two: across -2, 2 (x -16, 16 at mu 8); the all-fly air layer flies a chevron (FRM-001 v10)
	// with the leader at the origin and the second unit back left, so its centre is (-8.16, -13.936); Assign pairs in id order at the origin tie,
	// priorities 1 then 2: the leaders are 2 and 4. Centre the mean slot (0, 0); extent x the span 32, z the floor 2.1.
	std::vector<Member> m = {Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Support, 2), Unit(4, Role::Support, 2)};
	m[0].speed = 30;
	m[1].speed = 40;
	m[2].speed = 120;
	m[3].speed = 100;
	m[2].fly = m[3].fly = true;
	std::vector<Member> ground, air;
	SplitByLayer(m, ground, air);
	KT1_CHECK_EQ(ground.size(), size_t(2));
	KT1_CHECK_EQ(air.size(), size_t(2));
	KT1_CHECK(ground[0].id == 1 && ground[1].id == 2 && air[0].id == 3 && air[1].id == 4);
	KT1_CHECK(LayerOf(m[0]) == Layer::Ground && LayerOf(m[2]) == Layer::Air);
	Plan gp, ap;
	MakePlan(ground, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, gp);
	MakePlan(air, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, ap);
	KT1_CHECK_EQ(gp.slots.size(), size_t(2));
	KT1_CHECK_EQ(ap.slots.size(), size_t(2));
	KT1_CHECK(Find(gp.slots, 1) != nullptr && Find(gp.slots, 2) != nullptr && Find(gp.slots, 3) == nullptr && Find(gp.slots, 4) == nullptr);
	KT1_CHECK(Find(ap.slots, 3) != nullptr && Find(ap.slots, 4) != nullptr && Find(ap.slots, 1) == nullptr && Find(ap.slots, 2) == nullptr);
	KT1_CHECK_EQ(Slowest(ground), static_cast<Num>(30));
	KT1_CHECK_EQ(Slowest(air), static_cast<Num>(100));
	KT1_CHECK(Find(gp.slots, 1)->leaderPriority == 1 && Find(gp.slots, 2)->leaderPriority == 2);
	KT1_CHECK(Find(ap.slots, 3)->leaderPriority == 1 && Find(ap.slots, 4)->leaderPriority == 2);
	KT1_CHECK_EQ(LeaderOf(gp.slots), static_cast<UnitId>(2));
	KT1_CHECK_EQ(LeaderOf(ap.slots), static_cast<UnitId>(4));
	const LayerInfo gi = InfoOfPlan(Layer::Ground, gp, ground);
	const LayerInfo ai = InfoOfPlan(Layer::Air, ap, air);
	KT1_CHECK(gi.layer == Layer::Ground && gi.leader == 2 && gi.slowest == 30 && gi.cx == 0 && gi.cz == 0 && gi.extentX == 32 && gi.extentZ == static_cast<Num>(2.1));
	KT1_CHECK_EQ(ai.leader, 4);
	KT1_CHECK_EQ(ai.slowest, static_cast<Num>(100));
	KT1_CHECK(ai.layer == Layer::Air);
	KT1_CHECK(std::fabs(ai.cx - static_cast<Num>(-8.16)) < 1e-3 && std::fabs(ai.cz - static_cast<Num>(-13.936)) < 1e-3);
	KT1_CHECK(Overlap(gi, ai));
}

KT1_CASE("FRM-CORE-LEADER", "FRM-002 v2: the strictly highest leader priority over 0 leads; a tie goes to the lowest unit id") {
	const auto slot = [](UnitId id, int32_t priority) {
		Slot s;
		s.id = id;
		s.leaderPriority = priority;
		return s;
	};
	const std::vector<Slot> slots = {slot(7, 5), slot(2, 5), slot(9, 1)};
	KT1_CHECK_EQ(LeaderOf(slots), static_cast<UnitId>(2));
	KT1_CHECK_EQ(LeaderOf(std::vector<Slot>{slot(7, 0), slot(2, 0)}), static_cast<UnitId>(-1));
	KT1_CHECK_EQ(LeaderOf(std::vector<Slot>{}), static_cast<UnitId>(-1));
}

KT1_CASE("FRM-CORE-MERGE", "FRM-002 v2: overlapping layers merge into the ground group's; apart layers are unchanged") {
	// ground centre (0, 0) extent 4 slowest 30 leader 2; air centre (5, 0) extent 6 slowest 100 leader 4:
	// x intervals [-4, 4] and [-1, 11] overlap (z alike), so both take slowest 30, the air leader follows (2),
	// both extents the larger floored at 10.5, and the air centre becomes the ground centre
	LayerInfo ground;
	ground.layer = Layer::Ground;
	ground.leader = 2;
	ground.slowest = 30;
	ground.extentX = 4;
	ground.extentZ = 4;
	LayerInfo air;
	air.layer = Layer::Air;
	air.leader = 4;
	air.slowest = 100;
	air.cx = 5;
	air.extentX = 6;
	air.extentZ = 6;
	KT1_CHECK(Overlap(ground, air));
	MergeLayers(ground, air);
	KT1_CHECK(ground.slowest == 30 && air.slowest == 30 && air.leader == 2 && ground.leader == 2);
	KT1_CHECK(ground.extentX == static_cast<Num>(10.5) && ground.extentZ == static_cast<Num>(10.5) && air.extentX == static_cast<Num>(10.5) && air.extentZ == static_cast<Num>(10.5));
	KT1_CHECK(air.cx == 0 && air.cz == 0 && ground.cx == 0 && ground.cz == 0);
	air.leader = 4;   // apart again: centre (100, 0) is disjoint from the ground centre +- extent
	air.slowest = 100;
	air.cx = 100;
	air.extentX = 6;
	air.extentZ = 6;
	KT1_CHECK(!Overlap(ground, air));
	MergeLayers(ground, air);
	KT1_CHECK(air.slowest == 100 && air.leader == 4 && air.cx == 100 && air.extentX == 6 && air.extentZ == 6);
}

KT1_CASE("FRM-CORE-HOLD", "frm_formations.lua: which order ends a hold, the speed cap and the route direction") {
	HoldRecord h;
	h.x = 100;
	h.z = 100;
	// REWRITE = 4 * 8 = 32 elmos: a gadget's goal 30 off keeps the hold, 33 off ends it; any player order ends it
	KT1_CHECK(!OrderEndsHold(true, true, 130, 100, h, 8, false));
	KT1_CHECK(OrderEndsHold(true, true, 133, 100, h, 8, false));
	KT1_CHECK(OrderEndsHold(true, true, 101, 100, h, 8, true));
	KT1_CHECK(!OrderEndsHold(false, true, 900, 100, h, 8, true));
	// MOV-012 v7: fliers are capped too
	KT1_CHECK(CapOnMove(true, 2, false, 30, 50) && !CapOnMove(true, 1, false, 30, 50) && CapOnMove(true, 2, true, 30, 50));
	KT1_CHECK(CapOnMove(true, 2, false, 30, 50) && !CapOnMove(true, 1, false, 30, 50) && CapOnMove(true, 2, true, 30, 50));   // FRM-002 v2: the slots are counted per layer, either layer caps
	KT1_CHECK(CapOnMove(true, 2, false, 30, 50) && !CapOnMove(true, 1, false, 30, 50) && CapOnMove(true, 2, true, 30, 50));
	KT1_CHECK(!CapOnMove(false, 2, false, 30, 50) && !CapOnMove(true, 2, false, 50, 50));
	// centre (0/2 + 100/2, 0) = (50, 0), destination (50, 100): rl 100, direction (0, 1)
	std::vector<Member> m = {Unit(1, Role::Front, 1, 0, 0), Unit(2, Role::Front, 1, 100, 0)};
	Num dx = 9, dz = 9;
	RouteDirection(m, 50, 100, dx, dz);
	KT1_CHECK(dx == 0 && dz == 1);
	RouteDirection(m, 50, 0, dx, dz);   // rl 0 <= 1: no direction
	KT1_CHECK(dx == 0 && dz == 0);
}

KT1_CASE("FRM-CORE-LANE", "FRM-005 v1: same formation layer - same positive group, neither unit attacking") {
	KT1_CHECK(SameFormationLayer(7, 7, false, false));
	KT1_CHECK(!SameFormationLayer(7, 7, true, false));
	KT1_CHECK(!SameFormationLayer(7, 7, false, true));
	KT1_CHECK(!SameFormationLayer(7, 7, true, true));
	KT1_CHECK(!SameFormationLayer(7, 8, false, false));
	KT1_CHECK(!SameFormationLayer(-1, -1, false, false));
	KT1_CHECK(!SameFormationLayer(7, -1, false, false));
	KT1_CHECK(!SameFormationLayer(0, 0, false, false));
}

KT1_CASE("FRM-CORE-LAG", "FRM-001 v8 R11 to R14: the lag along the route, the group pace and the speed each member wants") {
	HoldRecord h;
	h.x = 100;
	// lag = ((100 - 60) * 1 + 0) / 8 = 5
	KT1_CHECK_EQ(Lag(h, 60, 0, 1, 0, 8), static_cast<Num>(5));
	// SF-FRM-8 values (FRM-001 v8 cases K to O): pace factor 0.8, ahead 0.6, waiting 0.55
	SpeedValues v;
	v.paceFactor = static_cast<Num>(0.8);
	v.aheadShare = static_cast<Num>(0.6);
	v.waitingShare = static_cast<Num>(0.55);
	KT1_CHECK_EQ(GroupPace(40, v), static_cast<Num>(40) * static_cast<Num>(0.8));                     // R11 (case K: 4.0 -> 3.2)
	KT1_CHECK_EQ(GroupPace(40, SpeedValues{}), static_cast<Num>(40));                                   // no speed table: the slowest's top speed
	KT1_CHECK_EQ(MedianLag({7, 1, 3}), static_cast<Num>(3));
	KT1_CHECK_EQ(MemberExcess(27, false, 0, 25), static_cast<Num>(27));                                // behind a far slowest: behind (R13)
	KT1_CHECK_EQ(MemberExcess(0, false, 0, 25), static_cast<Num>(-25));                                // the formed part: ahead (R14)
	KT1_CHECK_EQ(MemberExcess(12, false, 0, 10), static_cast<Num>(2));                                 // the slowest not far: its place rules
	KT1_CHECK_EQ(Trails(10, 0, true), true);                                                           // R16
	KT1_CHECK_EQ(Trails(10, 0, false), false);                                                         // the slowest speed: R14's rule
	KT1_CHECK_EQ(Trails(3, 0, true), false);
	KT1_CHECK_EQ(MedianLag({4, 1, 3, 2}), static_cast<Num>(2));                                       // the lower middle of an even count
	const Num pace = 16;
	KT1_CHECK_EQ(PlaceWant(0, false, false, pace, 40, v), pace);                                       // R11: at its place
	KT1_CHECK_EQ(PlaceWant(static_cast<Num>(1.5), false, false, pace, 40, v), pace);                    // within the band
	KT1_CHECK_EQ(PlaceWant(-30, false, false, pace, 40, v), pace * static_cast<Num>(0.6));             // R12 (case M: 0.96 of 1.6)
	KT1_CHECK_EQ(PlaceWant(40, false, false, pace, 40, v), static_cast<Num>(40));                      // R13 (case N: its own 4.0)
	KT1_CHECK_EQ(PlaceWant(0, false, false, pace, 40, v, true), pace * static_cast<Num>(0.6));         // R16: the front slows
	KT1_CHECK_EQ(PlaceWant(10, false, false, pace, 40, v, true), static_cast<Num>(40));                // R16: the trailing member closes
	KT1_CHECK_EQ(PlaceWant(0, true, false, pace, 40, v), pace * static_cast<Num>(0.55));               // R14 (case O: 0.88)
	KT1_CHECK_EQ(PlaceWant(-5, true, false, pace, 40, v), pace * static_cast<Num>(0.55));              // R14 over R12
	KT1_CHECK_EQ(PlaceWant(60, true, true, pace, 20, v), static_cast<Num>(20));                        // the far slowest: its own top speed
	KT1_CHECK_EQ(PlaceWant(0, false, false, pace, 10, v), static_cast<Num>(10));                       // never over its own top speed
	KT1_CHECK(!SlowestFar(20) && SlowestFar(static_cast<Num>(20.5)));
	{   // FRM-001 v9 R15: the back-up (case P: 2.5 behind 2.0, 40 behind, fixture 0.7 / 6 / 6)
		SpeedValues b;
		b.backupPeakShare = static_cast<Num>(0.7); b.backupDistance = 6; b.backupEndS = 6;
		KT1_CHECK(BackupWanted(static_cast<Num>(2.5), 2, 40, true, 1, b));
		KT1_CHECK(!BackupWanted(static_cast<Num>(2.5), 2, 40, false, 1, b));                          // X4: a kind that does not cause it
		KT1_CHECK(!BackupWanted(2, 2, 40, true, 1, b));                                                // the slowest trailing: R14, not R15
		KT1_CHECK(!BackupWanted(static_cast<Num>(2.5), 2, 20, true, 1, b));                           // not far behind
		KT1_CHECK(!BackupWanted(static_cast<Num>(2.5), 2, 40, true, 6, b));                           // by the end time: no more
		KT1_CHECK(!BackupWanted(static_cast<Num>(2.5), 2, 40, true, 1, v));                           // no back-up values: none
	}
	KT1_CHECK(PlaceOffset(10) == 2 && PlaceOffset(-10) == -2 && PlaceOffset(1) == 1);                  // FRM-001-H and J: held to a rank's depth
	KT1_CHECK(NearerPlace(1, -3, 0) && !NearerPlace(30, 2, 0) && NearerPlace(-1, 3, 0));                // ties: the one nearest the place
	KT1_CHECK_EQ(MemberExcess(-30, false, 0, 0), static_cast<Num>(-30));                             // case M: the unit ahead, from the median
	KT1_CHECK_EQ(MemberExcess(15, true, 0, 15), static_cast<Num>(15));                               // case O, near: the slowest behind the median
	KT1_CHECK_EQ(MemberExcess(0, false, 0, 15), static_cast<Num>(-15));                              // case O, near: the others ahead of it
	KT1_CHECK_EQ(MemberExcess(40, false, 0, -1), static_cast<Num>(40));                              // case N: a slowest ahead of the median is not the place
}

KT1_CASE("FRM-CORE-LAW", "formation speed law, per layer: aircraft capped too, the reference lag is the midpoint, the air gain gentler") {
	KT1_CHECK(CapOnMove(true, 2, true, 30, 50));                                                    // a flier is capped like any member
	KT1_CHECK(!CapOnMove(true, 2, true, 50, 50));                                                   // pace at its own top speed: no cap
	KT1_CHECK_EQ(MidpointLag(std::vector<Num>{0, 10, 30}), static_cast<Num>(15));                    // (0 + 30) / 2
	KT1_CHECK_EQ(MidpointLag(std::vector<Num>{5}), static_cast<Num>(5));
	KT1_CHECK_EQ(MidpointLag(std::span<const Num>{}), static_cast<Num>(0));
	// slowest 10, own 30, reference 15: at the reference the scale is 1, so 10 x 0.85 = 8.5
	KT1_CHECK_EQ(LawWant(15, 15, 10, 30, false), static_cast<Num>(8.5));
	// one map unit behind: ground scale 1 + 0.1 x 4 = 1.4 -> 11.9; air 1 + 0.1 x 1.5 = 1.15 -> 9.775
	const Num ground = LawWant(16, 15, 10, 30, false);
	const Num air = LawWant(16, 15, 10, 30, true);
	KT1_CHECK(ground > 11 && ground < 12);
	KT1_CHECK(air > 9 && air < static_cast<Num>(10.5) && air < ground);
	// far ahead: the gain clamps at -5, scale 1 - 0.1 x 5 = 0.5 -> 4.25
	const Num ahead = LawWant(15 - 100, 15, 10, 30, false);
	KT1_CHECK(ahead > static_cast<Num>(4.24) && ahead < static_cast<Num>(4.26));
	KT1_CHECK_EQ(LawWant(115, 15, 10, 12, false), static_cast<Num>(12));                            // far behind: its own top speed, never over
}

KT1_CASE("FRM-TRAVEL-UNCAPPED", "FRM-001-J: the slowest members set the travel pace even when only faster members need a cap") {
	// Four members of each speed, in elmos per second. Only the faster eight reach the lag loop.
	SpeedValues speed;
	HoldRecord held;
	held.slowest = 12;
	const Num pace = GroupPace(held.slowest, speed);
	KT1_CHECK_EQ(pace, Num(12));
	KT1_CHECK(!CapOnMove(true, 12, false, pace, 12));
	for (const Num own: {Num(20), Num(32)}) {
		KT1_CHECK(CapOnMove(true, 12, false, pace, own));
		for (const Num lag: {Num(55), Num(60), Num(65)})
			KT1_CHECK_EQ(TravelWant(lag, 60, 20, own, false, held, speed), pace);
	}
	// A reduced pace still places all three speeds in the feedback loop.
	speed.paceFactor = Num(0.85);
	KT1_CHECK(CapOnMove(true, 12, false, GroupPace(12, speed), 12));
	for (const bool fly: {false, true})
		KT1_CHECK_EQ(TravelWant(61, 60, 12, 20, fly, held, speed), LawWant(61, 60, 12, 20, fly));
}

KT1_CASE("FRM-RETRY-PREFIX", "An internal attack and fight hide a patrol or shifted order from the two-command rest look") {
	struct Entry {
		int32_t id;
		bool internal;
		bool IsInternalOrder() const { return internal; }
	};
	HoldRecord h;
	h.order = 15;
	std::vector<Entry> q = {{20, true}, {16, true}, {15, false}, {15, false}};
	KT1_CHECK(AtRest(h, true, true, 48, 8, true, true) == RestStep::Retry && !RetryByWaypoint(48, 8));
	KT1_CHECK(!RetryFromQueue(h, 10, 30, q));
	q = {{10, true}, {16, true}, {20, true}, {10, false}};
	KT1_CHECK(!RetryFromQueue(h, 40, 30, q));
	KT1_CHECK(h.retries == 0 && h.retryAt == 0);
	// Genuine obstacle recovery still runs on the original cadence.
	q.pop_back();
	KT1_CHECK(RetryFromQueue(h, 40, 30, q) && h.retries == 1 && h.retryAt == 70);
	q.clear();
	KT1_CHECK(!RetryFromQueue(h, 69, 30, q));
	KT1_CHECK(RetryFromQueue(h, 70, 30, q) && h.retries == 2);
}

KT1_CASE("FRM-CORE-REST", "frm_formations.lua at rest: retry, back point, turn step and the settle time") {
	HoldRecord h;
	h.x = 100;
	h.z = 100;
	h.fx = 0;
	h.fz = 1;
	h.front = true;
	KT1_CHECK(OnSlot(8, 8) && !OnSlot(static_cast<Num>(8.5), 8));                         // ON_SLOT 1 map unit
	KT1_CHECK(AtRest(h, true, true, 20, 8, false, false) == RestStep::Retry);
	KT1_CHECK(AtRest(h, true, true, 5, 8, false, false) == RestStep::Turn);
	KT1_CHECK(AtRest(h, false, false, 5, 8, true, false) == RestStep::OtherOrder);
	KT1_CHECK(AtRest(h, false, false, 5, 8, true, true) == RestStep::None);
	// 11-048: a fight order rewritten to the game's attack-move stays the hold's own (ids: move 10, waypoint 50, fight 16, amove 39404)
	// 11-049: an attack (20) is the hold's own too
	KT1_CHECK(FirstIsOwn(39404, 16, 10, 50, 16, 39404, 20) && FirstIsOwn(16, 39404, 10, 50, 16, 39404, 20));
	KT1_CHECK(FirstIsOwn(10, 15, 10, 50, 16, 39404, 20) && FirstIsOwn(50, 15, 10, 50, 16, 39404, 20));
	KT1_CHECK(!FirstIsOwn(39404, 15, 10, 50, 16, 39404, 20) && FirstIsOwn(20, 16, 10, 50, 16, 39404, 20));
	h.retries = 10;
	KT1_CHECK(AtRest(h, true, true, 20, 8, false, false) == RestStep::Turn);              // retries spent
	h.retries = 0;
	KT1_CHECK(RetryDue(h, 0, 30) && h.retries == 1 && h.retryAt == 30 && !RetryDue(h, 29, 30));
	KT1_CHECK(RetryByWaypoint(32, 8) && !RetryByWaypoint(33, 8));                         // 4 map units
	Num bx = 0, bz = 0;
	BackPoint(h, 8, bx, bz);                                                               // 100 + 1 * 1 * 3 * 8
	KT1_CHECK(bx == 100 && bz == 124);
	h.front = false;
	BackPoint(h, 8, bx, bz);
	KT1_CHECK(bz == 76);
	// turn rate 32768 COB: step pi, so a diff of 0.5 lands on the facing; rate 0 counts as 1: 2 pi / 65536 per frame
	KT1_CHECK_EQ(TurnStep(0, static_cast<Num>(0.5), 32768), static_cast<Num>(0));
	const Num a = TurnStep(0, static_cast<Num>(0.5), 0);
	KT1_CHECK(a < static_cast<Num>(0.5) && a > static_cast<Num>(0.4998));
	const Num w = TurnStep(3, -3, 0);   // diff wraps to 6 - 2 pi < 0: turns down through -pi
	KT1_CHECK(w < -3);
	KT1_CHECK(!SettleEnds(h, 0, 30) && !SettleEnds(h, 300, 30) && SettleEnds(h, 301, 30));
}

KT1_CASE("FRM-PORT-FORMATTACK", "11-049 FormAttack: an attack keeps the hold while the member fights; an area attack still ends it") {
	// engine ids: move 10, patrol 15, fight 16, attack 20, area attack 21; the waypoint 50 and amove 39404 literals as FRM-CORE-REST
	KT1_CHECK(FirstIsOwn(20, 15, 10, 50, 16, 39404, 20));    // an attack front over a held patrol: the hold's own
	KT1_CHECK(FirstIsOwn(20, 16, 10, 50, 16, 39404, 20));    // 11-048's fight/amove pair still, the attack on top
	KT1_CHECK(!FirstIsOwn(21, 15, 10, 50, 16, 39404, 20));   // an area attack is another order
	HoldRecord h;
	h.x = 100;
	h.z = 100;
	// at rest with the queue's first order an attack: no other-order step, the hold is kept while the unit fights
	KT1_CHECK(AtRest(h, false, false, 5, 8, true, FirstIsOwn(20, 15, 10, 50, 16, 39404, 20)) == RestStep::None);
	// an attack no longer ends the hold (Ends(CMD_ATTACK) false, so neither far nor the player); an area attack still does
	KT1_CHECK(!OrderEndsHold(false, false, 999, 999, h, 8, true));
	KT1_CHECK(OrderEndsHold(true, false, 999, 999, h, 8, true));
}

KT1_CASE("FRM-QUEUED-PLAIN-ORDER", "a plain order queued behind a formation move leaves the hold until it is the unit's front order") {
	// engine ids: move 10, patrol 15, fight 16, attack 20, area attack 21; the waypoint 50 and amove 39404 literals as FRM-CORE-REST
	HoldRecord h;
	h.x = 100;
	h.z = 100;
	h.order = 10;
	const auto own = [&h](int32_t cmd) { return FirstIsOwn(cmd, h.order, 10, 50, 16, 39404, 20); };
	// the slot's order: at the slot or rewritten 30 off; not 33 off, and not a patrol start at the very point
	KT1_CHECK(RunsSlot(own(10), 100, 100, h, 8) && RunsSlot(own(10), 130, 100, h, 8) && !RunsSlot(own(10), 133, 100, h, 8));
	KT1_CHECK(!RunsSlot(own(15), 100, 100, h, 8));
	// Shift move or patrol while the move runs: kept. At the slot, without Shift or after the move: the older rule decides
	KT1_CHECK(QueuedBehind(true, true, false));
	KT1_CHECK(!QueuedBehind(true, true, true) && !QueuedBehind(false, true, false) && !QueuedBehind(true, false, false));
	KT1_CHECK(!HoldPassed(true, true, false, true, own(10)));    // the slot's order still to do
	KT1_CHECK(HoldPassed(false, true, false, true, own(10)));    // the queued move is under way (a move is of the hold's kind)
	KT1_CHECK(HoldPassed(false, true, false, true, own(15)));    // the queued patrol, its start at the slot
	KT1_CHECK(HoldPassed(false, true, false, false, own(21)));   // a queued area attack
	KT1_CHECK(!HoldPassed(false, false, false, false, own(0)));  // nothing queued: the turn at the slot
	KT1_CHECK(!HoldPassed(false, true, true, true, own(10)));    // an internal step
	KT1_CHECK(!HoldPassed(false, true, false, false, own(20)));  // 11-049: a plain attack keeps it
}

KT1_CASE("FRM-CORE-RINGS", "FRM-005 v1 R3 on SF-FRM-5 (cases A, B): ring 1 holds 4 at 2, ring 2 4 at 4; 5 units squeeze into ring 1") {
	// P = { 1, 4, 1.5, 1 }, footprint 1: step 2. 8 units: 8 < 1.5 * 4 no -> take 4 (90, 180, 270, 360 at 2); 4 < 1.5 * 8 -> take 4 at 4
	const GuardValues P{1, 4, static_cast<Num>(1.5), 1};
	std::vector<RingPlace> out;
	const std::vector<Num> eight(8, 1), five(5, 1);
	Places(eight, P, out);
	KT1_CHECK_EQ(out.size(), size_t(8));
	KT1_CHECK((out[0] == RingPlace{1, 2, 90}) && (out[3] == RingPlace{1, 2, 360}) && (out[4] == RingPlace{2, 4, 90}) && (out[7] == RingPlace{2, 4, 360}));
	Places(five, P, out);   // 5 < 6: all five, 72 degrees apart
	KT1_CHECK(out.size() == 5 && (out[0] == RingPlace{1, 2, 72}) && (out[4] == RingPlace{1, 2, 360}));
	Places(std::vector<Num>(1, 1), P, out);
	KT1_CHECK(out.size() == 1 && (out[0] == RingPlace{1, 2, 360}));   // IN2: a lone guard has one too
	// base footprint: {1,1,2,2,2,3}: share 2, 1 has 2 -> 1; {3,3,3,1}: share 2, 1 has 1, 3 has 3 -> 3
	KT1_CHECK_EQ(BaseFootprint(std::vector<Num>{1, 1, 2, 2, 2, 3}), static_cast<Num>(1));
	KT1_CHECK_EQ(BaseFootprint(std::vector<Num>{3, 3, 3, 1}), static_cast<Num>(3));
}

static const GuardTrig TRIG{[](Num a) { return std::cos(a); }, [](Num a) { return std::sin(a); }};
static const GuardValues GUARD_FIXTURE{1, 4, static_cast<Num>(1.5), 1};   // SF-FRM-5
static bool Close(Num a, Num b) { return std::fabs(a - b) < static_cast<Num>(0.05); }
static const GuardSlot* SlotOfGuard(const std::vector<GuardSlot>& slots, UnitId unit) {
	for (const GuardSlot& s: slots) if (s.unit == unit) return &s;
	return nullptr;
}

KT1_CASE("FRM-GUARD-ASSIGN", "IN2: guards are placed by slot order, not unit order, by their own shape, and each takes a slot of its kind") {
	// four slots at 16: right, ahead, left, behind; filled from the rear: behind, left, right, ahead. Guard 1 is by the rear slot, but 2 is nearer
	const GuardedNow at{1000, 500, 0};
	const auto units = [](Num x, Num z) {
		return std::vector<GuardUnit>{{1, x + 4, z - 16, 1}, {2, x, z - 16, 1}, {3, x - 4, z + 16, 1}, {4, x, z + 16, 1}};
	};
	for (const Num off: {0, 700}) {   // where the guards stand as a group does not matter, only their shape
		const std::vector<GuardSlot> s = LayGuards(units(1000 + off, 500), at, 8, GUARD_FIXTURE, TRIG);
		KT1_CHECK_EQ(s.size(), size_t(4));
		KT1_CHECK(Close(SlotOfGuard(s, 2)->x, 1000) && Close(SlotOfGuard(s, 2)->z, 484));
		KT1_CHECK(Close(SlotOfGuard(s, 3)->x, 984) && Close(SlotOfGuard(s, 3)->z, 500));
		KT1_CHECK(Close(SlotOfGuard(s, 1)->x, 1016) && Close(SlotOfGuard(s, 1)->z, 500));
		KT1_CHECK(Close(SlotOfGuard(s, 4)->x, 1000) && Close(SlotOfGuard(s, 4)->z, 516));
	}
	// a lone guard: its slot is the guarded unit's own place
	const std::vector<GuardSlot> one = LayGuards(std::vector<GuardUnit>{{7, 900, 900, 1}}, at, 8, GUARD_FIXTURE, TRIG);
	KT1_CHECK(one.size() == 1 && Close(one[0].x, 1000) && Close(one[0].z, 500));
	KT1_CHECK(LayGuards({}, at, 8, GUARD_FIXTURE, TRIG).empty());
}

KT1_CASE("FRM-GUARD-TURN", "IN2: the slots follow the guarded unit and turn with it, the far ones slower; a place moves a tenth of its way an update") {
	constexpr Num QUARTER = static_cast<Num>(1.5707963);
	std::vector<GuardUnit> units;
	for (UnitId id = 1; id <= 8; ++id) units.push_back({id, static_cast<Num>(id), 0, 1});
	const GuardedNow at{0, 0, 0};
	std::vector<GuardSlot> s = LayGuards(units, at, 8, GUARD_FIXTURE, TRIG);   // four at 2 map units, four at 4
	KT1_CHECK_EQ(s.size(), size_t(8));
	std::vector<GuardSlot> still = s;
	MoveGuards(still, {80, 0, 0}, 0, 8, TRIG);
	for (size_t i = 0; i < s.size(); ++i) KT1_CHECK(Close(still[i].x, s[i].x + 8) && Close(still[i].z, s[i].z) && still[i].turn == 0);
	MoveGuards(s, {0, 0, QUARTER}, 0, 8, TRIG);
	for (const GuardSlot& g: s) {
		const bool outer = g.across * g.across + g.behind * g.behind > 9;
		// near 6% and far 1% of the turn left: 0.01 at the farthest, 0.035 at half that
		KT1_CHECK(std::fabs(g.turn - QUARTER * static_cast<Num>(outer ? 0.01 : 0.035)) < static_cast<Num>(0.001));
	}
	for (int i = 0; i < 1500; ++i) MoveGuards(s, {0, 0, QUARTER}, 0, 8, TRIG);
	for (const GuardSlot& g: s) {   // the unit faces +x now: what was ahead of it is at +x
		KT1_CHECK(Close(g.x, -g.behind * 8) && Close(g.z, -g.across * 8));
	}
	// the short way round
	std::vector<GuardSlot> back = LayGuards(units, {0, 0, 3}, 8, GUARD_FIXTURE, TRIG);
	MoveGuards(back, {0, 0, -3}, 3, 8, TRIG);
	KT1_CHECK(back[0].turn > 0 && back[0].turn < static_cast<Num>(0.02));
}

KT1_CASE("FRM-AIR-FP", "FRM-001 v10: bomber 4.16, gunship 3.12, other air 2.08, capped by tech (T1 2.08, T2 3.12, T3 4.16)") {
	// bases capped: bomber min(4.16, cap), gunship min(3.12, cap), fighter min(2.08, cap); no tech: the base
	KT1_CHECK_EQ(AirFootprint(true, false, 1, false, 1), static_cast<Num>(2.08));
	KT1_CHECK_EQ(AirFootprint(true, false, 2, false, 1), static_cast<Num>(3.12));
	KT1_CHECK_EQ(AirFootprint(true, false, 3, false, 1), static_cast<Num>(4.16));
	KT1_CHECK_EQ(AirFootprint(false, true, 1, false, 1), static_cast<Num>(2.08));
	KT1_CHECK_EQ(AirFootprint(false, true, 3, false, 1), static_cast<Num>(3.12));
	KT1_CHECK_EQ(AirFootprint(false, false, 3, false, 1), static_cast<Num>(2.08));
	KT1_CHECK_EQ(AirFootprint(true, false, 0, false, 1), static_cast<Num>(4.16));
}

KT1_CASE("FRM-AIR-FP-EXCL", "FRM-001 v10 gate: excluded units keep their fallback; a transport gunship is not excluded") {
	// excluded is the adapter's gate (experimental, transport that is no gunship, not air): the fallback comes back
	KT1_CHECK_EQ(AirFootprint(true, false, 3, true, 5), static_cast<Num>(5));
	KT1_CHECK_EQ(AirFootprint(false, false, 2, true, 5), static_cast<Num>(5));
	KT1_CHECK_EQ(AirFootprint(false, false, 1, true, 5), static_cast<Num>(5));
	KT1_CHECK_EQ(AirFootprint(false, true, 2, false, 5), static_cast<Num>(3.12));
}

KT1_CASE("FRM-AIR-FP-SLOT", "FRM-001 v10 on SF-FRM-1: a T3 bomber's 4.16 spaces slots 7.16 apart, a fighter's 2.08 only 5.08") {
	// slot = footprint + spacing_extra 3
	std::vector<Member> bombers = WithCats({Unit(1, Role::Front, 1), Unit(2, Role::Front, 1)});
	for (Member& u: bombers) u.footprint = AirFootprint(true, false, 3, false, 1);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(bombers, Kind::Line, Sf1(), Sf1Width, s), static_cast<Num>(7.16));
	std::vector<Member> fighters = WithCats({Unit(1, Role::Front, 2), Unit(2, Role::Front, 2)});
	for (Member& u: fighters) u.footprint = AirFootprint(false, false, 3, false, 1);
	KT1_CHECK_EQ(Slots(fighters, Kind::Line, Sf1(), Sf1Width, s), static_cast<Num>(5.08));
}

KT1_CASE("FRM-TYPE-ATTACK", "FRM-001 v10 attack (Line): the front rank holds no shield/anti-air/intel; anti-air ends, shields quarters, intel behind") {
	// Slot 4 (footprint 1 + spacing_extra 3), W = 7 for 12 units. Front rank: [artillery 11, fronts 1-5] at behind 0,
	// across -10..10. Behind rank of 6 at behind 4, across -10,-6,-2,2,6,10: anti-air 8,9 at the ends (-10, 10),
	// shields 6,7 at the quarters (-6, 6), the artillery centre and the intel filling the middle places.
	std::vector<Member> m = MixedMembers();
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, Sf1(), Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(12));
	for (const UnitId id: {6, 7, 8, 9, 10}) KT1_CHECK(Find(s, id)->behind > 0);
	KT1_CHECK(Find(s, 6)->across == -6 && Find(s, 7)->across == 6);
	KT1_CHECK(Find(s, 8)->behind == Find(s, 9)->behind && Find(s, 8)->across < 0 && Find(s, 9)->across > 0);
	KT1_CHECK(Find(s, 10)->behind > 0);
}

KT1_CASE("FRM-TYPE-GROWTH-AIR", "FRM-001 v10 growth (Compact): front row first, shields spread behind; an all-fly group flies in homogeneous chevrons") {
	{
		// block_width 3: row 0 is fronts 1-3 at behind 0; the shields end in the last row at across -4 and 4, behind 12
		std::vector<Member> m = MixedMembers();
		std::vector<Slot> s;
		Slots(m, Kind::Compact, Sf1(), Sf1Width, s);
		KT1_CHECK_EQ(s.size(), size_t(12));
		int32_t frontRow = 0;
		for (const Slot& x: s)
			if (x.behind == 0) {
				++frontRow;
				KT1_CHECK(x.cat == Category::Front);
			}
		KT1_CHECK_EQ(frontRow, 3);
		KT1_CHECK(Find(s, 6)->behind > 0 && Find(s, 7)->behind > 0 && Find(s, 6)->across != Find(s, 7)->across);
	}
	{
		// 7 flyers, growth width 1: chevrons of 2 anti-air (ids 1-2), 2 intel (6-7), 3 front (3-5), in that priority
		std::vector<Member> fly;
		for (UnitId id = 1; id <= 2; ++id) {
			Member u = Unit(id, Role::Support, 1);
			u.antiAir = true;
			u.fly = true;
			fly.push_back(u);
		}
		for (UnitId id = 3; id <= 5; ++id) {
			Member u = Unit(id, Role::Front, 2);
			u.fly = true;
			fly.push_back(u);
		}
		for (UnitId id = 6; id <= 7; ++id) {
			Member u = Unit(id, Role::Support, 3);
			u.intel = true;
			u.fly = true;
			fly.push_back(u);
		}
		fly = WithCats(fly);
		std::vector<Slot> s;
		Slots(fly, Kind::Compact, Sf1(), Sf1Width, s);
		KT1_CHECK_EQ(s.size(), size_t(7));
		KT1_CHECK(s[0].across == 0 && s[0].behind == 0);                 // the leader
		KT1_CHECK(s[0].cat == Category::AntiAir && s[1].cat == Category::AntiAir);   // the first chevron
		for (size_t i = 1; i < s.size(); ++i) KT1_CHECK(s[i].behind > 0);
		for (const Slot& x: s) {                                         // symmetric in across
			bool paired = false;
			for (const Slot& y: s) paired = paired || y.across == -x.across;
			KT1_CHECK(paired);
		}
	}
}

// the slot is one of the places with these indices
static bool OnPlaces(const GuardSlot& g, const std::vector<RingPlace>& places, const std::vector<int32_t>& at) {
	return std::any_of(at.begin(), at.end(), [&](int32_t i) {
		const RingPlace& p = places[static_cast<size_t>(i)];
		const Num a = p.angle * static_cast<Num>(3.14159265358979 / 180);
		return Close(g.across, p.distance * std::sin(a)) && Close(g.behind, p.distance * std::cos(a));
	});
}

KT1_CASE("FRM-TYPE-GUARD", "FRM-005 v1 R4 guard rings: the first ring always takes shields, stepped two apart; shield units take exactly those places") {
	// ring_places 6, squeeze 1.17: 12 places, ring 1 indices 0-5, ring 2 (squeezed) 6-11. Ring 1 always qualifies for
	// half (DS-000154): min(3, 3) = 3, stepped every 6/3 = 2 places from index 1: 1, 3, 5; none is left for ring 2.
	const GuardValues G{1, 6, static_cast<Num>(1.17), 0};
	std::vector<RingPlace> places;
	Places(std::vector<Num>(12, 1), G, places);
	KT1_CHECK_EQ(places.size(), size_t(12));
	std::vector<int32_t> designated;
	ShieldIndices(places, 3, G, designated);
	KT1_CHECK_EQ(designated.size(), size_t(3));
	for (const int32_t d: designated) KT1_CHECK_EQ(places[static_cast<size_t>(d)].ring, 1);
	for (size_t i = 1; i < designated.size(); ++i)
		if (places[static_cast<size_t>(designated[i])].ring == places[static_cast<size_t>(designated[i - 1])].ring)
			KT1_CHECK(designated[i] - designated[i - 1] >= 2);
	std::vector<GuardUnit> units;
	for (UnitId id = 1; id <= 12; ++id) units.push_back({id, static_cast<Num>(id), 0, 1, id >= 10});
	const std::vector<GuardSlot> out = LayGuards(units, {}, 8, G, TRIG);
	KT1_CHECK_EQ(out.size(), size_t(12));
	for (const GuardSlot& g: out) KT1_CHECK((g.unit >= 10) == OnPlaces(g, places, designated));
}

KT1_CASE("FRM-DS154-SHIELDS-INNER", "DS-000154: 15 guards with 2 shields on the default rings put both shields on the inner ring") {
	// first ring 2 (12 places), then ring 3 (3 places); 2 shields are under both pool shares of 15 + 12 + 6.1
	const GuardValues G;
	std::vector<RingPlace> places;
	Places(std::vector<Num>(15, 1), G, places);
	KT1_CHECK_EQ(places.size(), size_t(15));
	KT1_CHECK(places[11].ring == 2 && places[12].ring == 3);
	std::vector<int32_t> designated;
	ShieldIndices(places, 2, G, designated);
	KT1_CHECK_EQ(designated.size(), size_t(2));
	for (const int32_t d: designated) KT1_CHECK_EQ(places[static_cast<size_t>(d)].ring, 2);
	ShieldIndices(places, 0, G, designated);
	KT1_CHECK(designated.empty());
}

namespace {

// 03-046 land block fixture: separation 2.28, land steps {{1, 4}, {5, 10}}, one line width of 5
LayoutValues LandFixture() {
	LayoutValues F;
	F.hasBlocks = true;
	F.separation = static_cast<Num>(2.28);
	F.hasLand = true;
	F.landSteps = {{1, 4}, {5, 10}};
	F.landA = {{-1, 5}};
	return F;
}

} // namespace

KT1_CASE("FRM-CORE-LANDBLOCK-BIG", "03-046: a 3-cell front unit takes the centre anchor and its whole 3x3 block; the rest fill around it") {
	// median footprint 1: step 4; cells ceil(4 * 2.28 / 4) = 3 for id 1, 1 for the rest; W = 5. Centre anchor (col 2)
	// takes id 1: across (2 + 1 - 2) * 4 = 4, behind (0 + 1) * 4 = 4, occupying cols 2-4, rows 0-2. Cols 1 and 0 of
	// row 0 take id 2 and id 3; col 1 of rows 1 and 2 take id 4 and id 6, col 0 of row 1 takes id 5.
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) m.push_back(Unit(id, Role::Front, 1));
	m[0].footprint = 4;
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, LandFixture(), Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(6));
	KT1_CHECK(Find(s, 1)->across == 4 && Find(s, 1)->behind == 4);
	KT1_CHECK(Find(s, 2)->across == -4 && Find(s, 2)->behind == 0);
	KT1_CHECK(Find(s, 3)->across == -8 && Find(s, 3)->behind == 0);
	KT1_CHECK(Find(s, 4)->across == -4 && Find(s, 4)->behind == 4);
	KT1_CHECK(Find(s, 5)->across == -8 && Find(s, 5)->behind == 4);
	KT1_CHECK(Find(s, 6)->across == -4 && Find(s, 6)->behind == 8);
	for (const Slot& x: s)
		if (x.id != 1) KT1_CHECK(!(x.across >= 0 && x.across <= 8 && x.behind <= 8));   // inside id 1's block (across 0, 4, 8; behind 0, 4, 8)
	// Assign by position used to put the large member in a one-cell slot at the left edge.
	m[0].x = -100;
	Plan plan;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, LandFixture(), Sf1Width, plan);
	const Slot* large = Find(plan.slots, 1);
	KT1_CHECK(large && large->across == 4 && large->behind == 4);
	KT1_CHECK(Replan(plan.slots, m, 0, 0, 1, 0).empty());
}

KT1_CASE("FRM-CORE-LANDBLOCK-ROLES", "03-046: row 0 prefers front, then support at the ends; the 3-cell artillery waits for row 1") {
	// Front 1-3 and Support 5-6 footprint 1 (1 cell), Artillery 4 footprint 4 (3 cells); W = 5, step 4. Row 0 centre out:
	// front id 1 centre, id 2 left, id 3 right; at col 0 the artillery's block (cols 0-2) hits id 1 and id 2, so support
	// id 5 takes it, and support id 6 takes col 4 (where the artillery would overflow). Row 1 takes the artillery at its
	// centre anchor (col 2): across (2 + 1 - 2) * 4 = 4, behind (1 + 1) * 4 = 8.
	std::vector<Member> m = WithCats({Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Front, 1),
	                                  Unit(4, Role::Artillery, 2), Unit(5, Role::Support, 3), Unit(6, Role::Support, 3)});
	m[3].footprint = 4;
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, LandFixture(), Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(6));
	KT1_CHECK(Find(s, 1)->across == 0 && Find(s, 1)->behind == 0);
	KT1_CHECK(Find(s, 5)->across == -8 && Find(s, 5)->behind == 0);
	KT1_CHECK(Find(s, 6)->across == 8 && Find(s, 6)->behind == 0);
	KT1_CHECK(Find(s, 4)->across == 4 && Find(s, 4)->behind == 8);
}

KT1_CASE("FRM-BLOCK-KINDS", "MO4: 8 tanks, 2 shields, 2 anti-air, 2 artillery and 2 scouts: tanks in front, behind them anti-air at the ends, scouts, shields, artillery in the middle") {
	std::vector<Member> m;
	for (UnitId id = 1; id <= 8; ++id) m.push_back(Unit(id, Role::Front, 1));
	for (UnitId id = 9; id <= 16; ++id) m.push_back(Unit(id, id <= 14 ? Role::Support : Role::Artillery, 2 + (id - 9) / 2));
	m[8].shield = m[9].shield = true;
	m[10].antiAir = m[11].antiAir = true;
	m[12].intel = m[13].intel = true;
	m = WithCats(m);
	LayoutValues F = LandFixture();
	F.landA = {{16, 8}, {-1, 10}};
	std::vector<Slot> s;
	Slots(m, Kind::Line, F, Sf1Width, s);
	KT1_CHECK_EQ(s.size(), size_t(16));
	for (const Slot& x: s) KT1_CHECK_EQ(x.behind, static_cast<Num>(x.id <= 8 ? 0 : 4));
	const auto apart = [&s](UnitId a, UnitId b) { return std::abs(Find(s, a)->across) + std::abs(Find(s, b)->across); };
	KT1_CHECK(apart(11, 12) == 28 && apart(13, 14) == 20 && apart(9, 10) == 12 && apart(15, 16) == 4);
	// the opposite case: tanks only, one row
	m.resize(8);
	Slots(m, Kind::Line, F, Sf1Width, s);
	for (const Slot& x: s) KT1_CHECK_EQ(x.behind, static_cast<Num>(0));
}

KT1_CASE("FRM-BLOCK-TIERS", "MO4: the highest tier of a kind stands in front; a place that asks for tier 1 artillery first takes the lowest") {
	// formations.lua:106-120: 7 tier 1 tanks with low ids and 7 tier 3 tanks with high ones, 7 wide
	std::vector<Member> m;
	for (UnitId id = 1; id <= 14; ++id) {
		m.push_back(Unit(id, Role::Front, id <= 7 ? 1 : 2));
		m.back().tier = id <= 7 ? 1 : 3;
		m.back().x = id <= 7 ? 0 : 500;     // where they stand does not swap the tiers
	}
	m = WithCats(m);
	LayoutValues F = LandFixture();
	F.landA = {{16, 7}, {-1, 10}};
	Plan plan;
	std::vector<Slot> s;
	Slots(m, Kind::Line, F, Sf1Width, s);
	for (const Slot& x: s) KT1_CHECK((x.behind == 0) == (x.id > 7));
	MakePlan(m, {0, 0, 0, 1, 0, 8}, F, Sf1Width, plan);
	for (const Slot& x: plan.slots) KT1_CHECK(x.front == (x.id > 7));
	// the lists themselves: tanks make way for the lowest artillery, an artillery place takes the highest
	const auto rows7 = BlockRows(BlockLayer::Land, true, 7), rows8 = BlockRows(BlockLayer::Land, true, 8);
	KT1_CHECK(rows7[3][3] == 'r' && rows7[4][1] == 'r' && rows7[4][5] == 'r' && rows7[5][0] == 'R');
	KT1_CHECK(rows8[3][2] == 'r' && rows8[3][5] == 'r' && rows8[4][1] == 'r' && rows8[4][3] == 'r' && rows8[6][1] == 'R');
	// artillery alone: the front row asks for tanks, so the lowest tier fills it
	for (Member& a: m) a.role = Role::Artillery;
	m = WithCats(m);
	Slots(m, Kind::Line, F, Sf1Width, s);
	for (const Slot& x: s) KT1_CHECK((x.behind == 0) == (x.id <= 7));
}

KT1_CASE("FRM-BLOCK-SHIPS", "MO4: 6 frigates stand 5 + 1; a battleship and a cruiser go behind the frigates; submarines have a block of their own at the point") {
	LayoutValues F = LandFixture();
	F.hasNaval = true;
	F.navalStepFraction = static_cast<Num>(1.75);
	F.navalStepAbsolute = 4;
	F.navalLineBreak = static_cast<Num>(0.5);
	F.navalA = {{10, 8, 5, 4}, {21, 18, 7, 6}, {-1, -1, 11, 10}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) {
		m.push_back(Unit(id, Role::Front, 1));
		m.back().water = true;
		m.back().footprint = 6;                              // step max(10.5, 10) = 10.5; 6 x 1.15 / 10.5: one cell
		m.back().ship = 'f';
	}
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, F, Sf1Width, s), static_cast<Num>(10.5));
	int32_t front = 0;
	for (const Slot& x: s) front += x.behind == 0 ? 1 : 0;
	KT1_CHECK(front == 5 && Find(s, 6)->behind == static_cast<Num>(15.75) && Find(s, 6)->across == 0);
	// five frigates, then a battleship (id 1) and a cruiser (id 2) behind; one submarine beside them, its own front row
	for (UnitId id = 7; id <= 8; ++id) { m.push_back(m[5]); m.back().id = id; }
	m[0].ship = 'b';
	m[1].ship = 'c';
	m[7].sub = true;
	Slots(m, Kind::Line, F, Sf1Width, s);
	KT1_CHECK_EQ(s.size(), size_t(8));
	for (const UnitId id: {3, 4, 5, 6, 7, 8}) KT1_CHECK_EQ(Find(s, id)->behind, static_cast<Num>(0));
	KT1_CHECK(Find(s, 1)->behind > 0 && Find(s, 2)->behind > 0);
}

KT1_CASE("FRM-SHIP-DEFS", "MO4: a def with a ship letter stands with the ships though it has no water depth; a tank does not") {
	constexpr float NONE_GIVEN = -10e6f;   // UnitDef.cpp's own
	KT1_CHECK(StandsWithShips(NONE_GIVEN, 'f') && StandsWithShips(NONE_GIVEN, 's') && StandsWithShips(12, '\0'));
	KT1_CHECK(!StandsWithShips(NONE_GIVEN, '\0') && !StandsWithShips(0, '\0'));
}

KT1_CASE("FRM-CORE-LANDBLOCK-EVEN", "03-046: an even-sized unit is barred from the centre of an odd row; the next unit takes it") {
	// Front id 1 footprint 3 (2 cells), ids 2-5 footprint 1; W = 5, step 4. At the centre anchor id 1 (even size, not the
	// last unit) is skipped and id 2 takes 0/0; id 3 takes col 1. At col 3 id 1 fits (cols 3-4): across (3 + 0.5 - 2) * 4
	// = 6, behind (0 + 0.5) * 4 = 2. Id 5, the last, takes the centre of row 1: 0/4.
	std::vector<Member> m;
	for (UnitId id = 1; id <= 5; ++id) m.push_back(Unit(id, Role::Front, 1));
	m[0].footprint = 3;
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, LandFixture(), Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(5));
	KT1_CHECK(Find(s, 2)->across == 0 && Find(s, 2)->behind == 0);
	KT1_CHECK(Find(s, 3)->across == -4 && Find(s, 3)->behind == 0);
	KT1_CHECK(Find(s, 1)->across == 6 && Find(s, 1)->behind == 2);
	KT1_CHECK(Find(s, 4)->across == -8 && Find(s, 4)->behind == 0);
	KT1_CHECK(Find(s, 5)->across == 0 && Find(s, 5)->behind == 4);
}

KT1_CASE("FRM-CORE-LANDBLOCK-OCCUPIED", "03-046 review: the parity shortening applies only to a fresh row, not one a large unit occupies") {
	// W = 4, step 4: id 1 footprint 3 (2 cells), ids 2-6 footprint 1. Row 0 centre out (cols 1, 2, 0, 3): id 1 at col 1
	// (0/2, block cols 1-2, rows 0-1), id 2 at col 0, id 3 at col 3. Row 1 is partly occupied by id 1, so it keeps its
	// full length 4: id 4 at col 0 (-6/4) and id 5 at col 3 (6/4) -- shortening there would drop col 3 and defer id 5.
	// Row 2 is fresh: one unit left of even parity shortens it to 3, and id 6 takes its centre, on the centre line (0/8).
	LayoutValues F = LandFixture();
	F.landA = {{-1, 4}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) m.push_back(Unit(id, Role::Front, 1));
	m[0].footprint = 3;
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, F, Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(6));
	KT1_CHECK(Find(s, 1)->across == 0 && Find(s, 1)->behind == 2);
	KT1_CHECK(Find(s, 2)->across == -6 && Find(s, 2)->behind == 0);
	KT1_CHECK(Find(s, 3)->across == 6 && Find(s, 3)->behind == 0);
	KT1_CHECK(Find(s, 4)->across == -6 && Find(s, 4)->behind == 4);
	KT1_CHECK(Find(s, 5)->across == 6 && Find(s, 5)->behind == 4);
	KT1_CHECK(Find(s, 6)->across == 0 && Find(s, 6)->behind == 8);
}

KT1_CASE("FRM-CORE-LANDBLOCK-DEFAULTS", "03-046: no land steps falls back to the median step; no land tables use the default widths") {
	// empty steps: step = max(median * 2.78, median + 2.05); six footprint-1 units: median 1, step 1 + 2.05 = 3.05,
	// 1 cell each, area 6: line (attack) <= 16.5 gives width 8, compact (growth) <= 12.5 gives width 4
	LayoutValues F = LandFixture();
	F.landSteps.clear();
	F.landA.clear();   // landB is already empty
	std::vector<Member> m;
	for (UnitId id = 1; id <= 6; ++id) m.push_back(Unit(id, Role::Front, 1));
	Block b;
	KT1_CHECK(BlockOf(m, Kind::Line, F, b) && b.land && b.width == 8);
	KT1_CHECK_EQ(b.step, static_cast<Num>(1) + static_cast<Num>(2.05));
	KT1_CHECK(BlockOf(m, Kind::Compact, F, b) && b.width == 4);
	// three footprint-4 units: median 4, step 4 * 2.78 = 11.12 (the other side of the max),
	// cells ceil(4 * 2.28 / 11.12) = 1, area 3: line width 8, compact <= 3.5 gives width 3
	m = {Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Front, 1)};
	for (Member& u: m) u.footprint = 4;
	KT1_CHECK(BlockOf(m, Kind::Line, F, b) && b.width == 8);
	KT1_CHECK_EQ(b.step, static_cast<Num>(4) * static_cast<Num>(2.78));
	KT1_CHECK(BlockOf(m, Kind::Compact, F, b) && b.width == 3);
	// seventeen footprint-1 units: area 17: line <= 30.5 gives width 10, compact <= 20.5 gives width 5
	m.clear();
	for (UnitId id = 1; id <= 17; ++id) m.push_back(Unit(id, Role::Front, 1));
	KT1_CHECK(BlockOf(m, Kind::Line, F, b) && b.width == 10);
	KT1_CHECK(BlockOf(m, Kind::Compact, F, b) && b.width == 5);
}

KT1_CASE("FRM-CORE-LANDBLOCK-COMPACT", "03-046: a Compact kind takes the land block too, at its landB width, centre out") {
	// landB width 3, step 4, four 1-cell fronts: row 0 centre out (col 1, then 0, then 2) takes ids 1-3 at 0, -4, 4;
	// id 4 takes the centre of row 1. (The plain compact branch would put id 1 at -4.)
	LayoutValues F = LandFixture();
	F.landB = {{-1, 3}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 4; ++id) m.push_back(Unit(id, Role::Front, 1));
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Compact, F, Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(4));
	KT1_CHECK(Find(s, 1)->across == 0 && Find(s, 1)->behind == 0);
	KT1_CHECK(Find(s, 2)->across == -4 && Find(s, 2)->behind == 0);
	KT1_CHECK(Find(s, 3)->across == 4 && Find(s, 3)->behind == 0);
	KT1_CHECK(Find(s, 4)->across == 0 && Find(s, 4)->behind == 4);
}

KT1_CASE("FRM-CORE-LANDBLOCK-FORCE", "03-046: a unit wider than the row is force-placed at column 0 of a fresh row") {
	// W = 2, median footprint 1, step 4: id 1 footprint 4 is 3 cells, wider than the row, so every anchor skips it;
	// id 2 (1 cell) takes col 0 of row 0 (-2/0). Row 1's scan places nothing, so id 1 is force-placed at its col 0:
	// across (0 + 1 - 0.5) * 4 = 2, behind (1 + 1) * 4 = 8.
	LayoutValues F = LandFixture();
	F.landA = {{-1, 2}};
	std::vector<Member> m = {Unit(1, Role::Front, 1), Unit(2, Role::Front, 1)};
	m[0].footprint = 4;
	m = WithCats(m);
	std::vector<Slot> s;
	KT1_CHECK_EQ(Slots(m, Kind::Line, F, Sf1Width, s), static_cast<Num>(4));
	KT1_CHECK_EQ(s.size(), size_t(2));
	KT1_CHECK(Find(s, 2)->across == -2 && Find(s, 2)->behind == 0);
	KT1_CHECK(Find(s, 1)->across == 2 && Find(s, 1)->behind == 8);
}

KT1_CASE("FRM-CORE-SLOTWORLD", "FRM-001 v10: a slot's world place from its stored offset, the centre and the facing") {
	// facing +x (fx 1, fz 0, rx 0, rz -1), offset (4, 8) map units, mu 8: x = 100 + (0 * 4 - 1 * 8) * 8 = 36,
	// z = 200 + (-1 * 4 - 0 * 8) * 8 = 168
	Num x = 0, z = 0;
	SlotWorld(100, 200, 1, 0, 0, -1, 4, 8, 8, x, z);
	KT1_CHECK(x == 36 && z == 168);
}

KT1_CASE("FRM-CORE-CENTREMOVE", "FRM-001 v10: moving the centre re-lays each held slot from its offset; the assignment is kept") {
	// 4 front units planned at (0, 0) facing +z; the holds keep each slot's offset. Centre (100, 200): every hold
	// moves by exactly that, id to offset as planned; the same centre again, a NaN centre and a missing group refuse
	std::vector<Member> m;
	for (UnitId id = 1; id <= 4; ++id) m.push_back(Unit(id, Role::Front, 7, 0, 0));
	Plan p;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, p);
	KT1_CHECK_EQ(p.slots.size(), size_t(4));
	State s;
	const int32_t group = s.NewGroup(0, 0);
	Group& g = s.groups[group];
	g.cx = 0;
	g.cz = 0;
	g.fx = p.fx;
	g.fz = p.fz;
	g.rx = p.rx;
	g.rz = p.rz;
	g.kind = p.kind;
	for (const Slot& slot: p.slots) {
		HoldRecord h;
		h.x = slot.x;
		h.z = slot.z;
		h.across = slot.across;
		h.behind = slot.behind;
		h.fx = p.fx;
		h.fz = p.fz;
		h.front = slot.front;
		h.group = group;
		h.settledSet = true;
		h.retryAt = 77;
		s.held[slot.id] = h;
		g.ids.push_back(slot.id);
	}
	KT1_CHECK(s.SetGroupCentre(group, 100, 200, 8));
	for (const Slot& slot: p.slots) {
		const HoldRecord& h = s.held[slot.id];
		KT1_CHECK(h.x == slot.x + 100 && h.z == slot.z + 200);
		KT1_CHECK(h.across == slot.across && h.behind == slot.behind);
		KT1_CHECK(!h.settledSet && h.retryAt == 0);
	}
	KT1_CHECK(!s.SetGroupCentre(group, 100, 200, 8));   // the same centre again
	KT1_CHECK(!s.SetGroupCentre(group, std::numeric_limits<Num>::quiet_NaN(), 300, 8));   // a NaN centre
	KT1_CHECK(!s.SetGroupCentre(group + 1, 500, 600, 8));   // no such group
	for (const Slot& slot: p.slots) {
		const HoldRecord& h = s.held[slot.id];
		KT1_CHECK(h.x == slot.x + 100 && h.z == slot.z + 200);
		KT1_CHECK(h.across == slot.across && h.behind == slot.behind);
	}
}

KT1_CASE("FRM-REMOVE-MARKER", "Deleting an active formation visit releases its hold and leaves other visits alone") {
	struct Entry {
		int32_t tag;
		Num x;
		bool internal = false;
		bool IsInternalOrder() const { return internal; }
	};
	using Removal = State::Removal;
	State s;
	HoldRecord a, b;
	a.x = 100;
	b.x = 300;
	a.group = s.NewGroup(0, 0);
	b.group = s.NewGroup(0, 0);
	s.held[1] = a;
	const Entry first{7, 100}, second{8, 300}, job{9, 100, true};
	const auto slot = [](const Entry& e, const HoldRecord& m) { return RunsSlot(true, e.x, 0, m, 8); };
	std::vector<Entry> q{first};
	const auto edit = [&](int tag, int other = -1) {
		const auto selected = [&](const Entry& e) { return e.tag == tag || e.tag == other; };
		const auto result = s.AfterRemoval(1, q, selected, slot);
		if (result == Removal::Advance) s.TakeAfterRemoval(1);
		if (result == Removal::End) s.DropHold(1);
		bool head = KT1::Core::Orders::RemoveQueued(q, selected, [](const Entry&) {});
		if (head) {
			if (KT1::Core::Orders::RequeueFinished(true, true, head)) q.push_back(q.front());
			q.erase(q.begin());
		}
		return result;
	};
	KT1_CHECK(edit(99) == Removal::Keep && q.size() == 1);
	KT1_CHECK(edit(7) == Removal::End && q.empty() && s.held.empty());   // even with repeat on
	s.held[1] = a;
	q = {job, first, second};
	KT1_CHECK(edit(9) == Removal::Keep);   // taking back an internal job
	KT1_CHECK(edit(8) == Removal::Keep && q.front().tag == 7);
	q = {{11, 104}, first};              // INSERT then REMOVE, inside rewrite allowance
	KT1_CHECK(edit(7) == Removal::Keep && q.front().tag == 11);
	q = {job, first, second};             // B is an independent order
	KT1_CHECK(edit(7) == Removal::End && q.size() == 2 && q.back().tag == 8);
	s.held[1] = a;
	s.next[1] = {b};
	q = {first, second};                  // B has a queued formation of its own
	KT1_CHECK(edit(7) == Removal::Advance && s.held[1].group == b.group && q.front().tag == 8);
	KT1_CHECK(edit(8) == Removal::End && s.held.empty() && q.empty());
	s.held[1] = a;
	s.next[1] = {b};
	q = {first, second};
	KT1_CHECK(edit(7, 8) == Removal::End && q.empty() && s.next.empty());

	// Same slot, different visit and group. Consume each selected tag once.
	HoldRecord back = a;
	back.group = s.NewGroup(0, 0);
	const auto circuit = [&] {
		s.held[1] = a;
		s.next[1] = {b, back};
		q = {first, second, {12, 100}};
	};
	circuit();
	KT1_CHECK(edit(12) == Removal::Keep && s.held[1].group == a.group);
	circuit();
	KT1_CHECK(edit(7) == Removal::Advance && s.held[1].group == b.group && q.front().tag == 8);
	KT1_CHECK(edit(8) == Removal::Advance && s.held[1].group == back.group && q.front().tag == 12);
	circuit();
	KT1_CHECK(edit(7, 8) == Removal::Advance && s.held[1].group == back.group && q.front().tag == 12);
	circuit();
	KT1_CHECK(edit(12, 7) == Removal::Advance && s.held[1].group == b.group && q.size() == 1);
	KT1_CHECK(s.next.empty() && s.HoldIn(1, back.group) == nullptr);
	circuit();
	KT1_CHECK(edit(8) == Removal::Keep);
	KT1_CHECK(edit(7) == Removal::Advance && s.held[1].group == back.group);

	// A1 B A2 C A3: removing both earlier As must leave C before A3.
	HoldRecord c = b, last = a;
	c.x = 500;
	c.group = s.NewGroup(0, 0);
	last.group = s.NewGroup(0, 0);
	const auto longRoute = [&] {
		circuit();
		s.next[1].push_back(c);
		s.next[1].push_back(last);
		q.push_back({13, 500});
		q.push_back({14, 100});
	};
	const auto inQueue = [&](const HoldRecord& m) {
		return std::any_of(q.begin(), q.end(), [&](const Entry& e) { return slot(e, m); });
	};
	for (const int mode: {0, 1, 2}) {
		longRoute();
		if (mode == 0) {
			KT1_CHECK(edit(7, 12) == Removal::Advance);
		} else if (mode == 1) {
			KT1_CHECK(edit(7) == Removal::Advance);
			KT1_CHECK(edit(12) == Removal::Keep);
		} else {
			KT1_CHECK(edit(12) == Removal::Keep && s.HoldIn(1, back.group) == nullptr);
			KT1_CHECK(edit(7) == Removal::Advance);
		}
		KT1_CHECK(s.HoldIn(1, a.group) == nullptr && s.HoldIn(1, back.group) == nullptr);
		KT1_CHECK(s.held[1].group == b.group && s.next[1].size() == 2);
		KT1_CHECK(q.size() == 3 && q.front().tag == 8 && q[1].tag == 13 && q.back().tag == 14);
		for (const auto group: {c.group, last.group}) {
			q.erase(q.begin());   // natural completion of B, then C
			const auto* due = s.NextDue(1, inQueue);
			KT1_CHECK(due && due->group == group);
			if (due) s.TakeNext(1);
			KT1_CHECK(s.held[1].group == group);
		}
		KT1_CHECK(s.next.empty() && s.HoldIn(1, back.group) == nullptr);
	}
	longRoute();
	q.insert(q.begin() + 2, {17, 700});   // a plain order between held visits
	KT1_CHECK(edit(99) == Removal::Keep && s.next[1].size() == 4);
	KT1_CHECK(edit(7, 12) == Removal::Advance && q.size() == 4 && q[1].tag == 17);
	KT1_CHECK(s.held[1].group == b.group && s.next[1].size() == 2 && !s.HoldIn(1, back.group));
	longRoute();
	q.insert(q.begin() + 2, {18, 104});   // A2 replacement inserted before its old tag
	KT1_CHECK(edit(12) == Removal::Keep && s.next[1].size() == 4 && s.HoldIn(1, back.group));
	KT1_CHECK(edit(18) == Removal::Keep && s.next[1].size() == 3 && !s.HoldIn(1, back.group));
}

KT1_CASE("FRM-DS128-QUEUED-HOLD", "DS-000128: a queued formation move leaves the running one's hold, group and pace alone until its order is done") {
	State s;
	std::vector<Num> queue;   // the unit's queue, by each order's x
	const auto inQueue = [&queue](const HoldRecord& h) { return std::find(queue.begin(), queue.end(), h.x) != queue.end(); };
	const auto hold = [&s](Num x) {
		HoldRecord h;
		h.x = x;
		h.group = s.NewGroup(0, 0);
		s.groups[h.group].ids = {1};
		return h;
	};
	HoldRecord a = hold(100);
	a.capped = true;
	s.held[1] = a;
	queue = {100, 200, 300, 400};
	KT1_CHECK(s.HoldRuns(1, inQueue));
	HoldRecord b = hold(200), c = hold(300), d = hold(400);
	b.capPending = true;
	s.next[1] = {b, c, d};
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.size() == 4);                          // a waiting hold keeps its group
	KT1_CHECK(s.NextDue(1, inQueue) == nullptr);              // A still under way
	KT1_CHECK(s.held[1].x == 100 && s.held[1].capped);
	// A done: B's hold is due, its cap goes on although C is still queued behind it
	queue = {200, 300, 400};
	KT1_CHECK(!s.HoldRuns(1, inQueue));
	KT1_CHECK(s.NextDue(1, inQueue) != nullptr);
	s.TakeNext(1);
	KT1_CHECK(s.held[1].x == 200 && s.held[1].capPending && s.next[1].size() == 2);
	KT1_CHECK(QueuedCapDue(true, 3, true) && QueuedCapDue(true, 1, false));
	KT1_CHECK(!QueuedCapDue(true, 2, false) && !QueuedCapDue(false, 1, true));
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.size() == 3 && s.groups.count(a.group) == 0);
	// C taken back while it waited: D follows B
	queue = {400};
	const HoldRecord* due = s.NextDue(1, inQueue);
	KT1_CHECK(due != nullptr && due->x == 400);
	s.TakeNext(1);
	KT1_CHECK(s.held[1].x == 400 && s.next.empty());
	// the last one over: its hold stays for the turn at the slot
	queue = {};
	KT1_CHECK(s.NextDue(1, inQueue) == nullptr && s.held.count(1) == 1);
	s.next[1] = {b};
	s.DropHold(1);
	KT1_CHECK(s.held.empty() && s.next.empty());
}

KT1_CASE("FRM-CORE-RIGIDTURN", "PARITY:MOVE-ATK-2: a turn under 108 degrees turns the held template about the centre") {
	State s;
	const int32_t group = s.NewGroup(0, 0);
	Group& g = s.groups[group];
	g.cx = 0; g.cz = 0; g.fx = 0; g.fz = 1; g.rx = 1; g.rz = 0;
	HoldRecord a; a.across = 2; a.behind = 0; a.group = group; a.fx = 0; a.fz = 1; a.settledSet = true;
	HoldRecord b; b.across = 0; b.behind = 3; b.group = group; b.fx = 0; b.fz = 1;
	s.held[1] = a; s.held[2] = b;
	// a quarter turn to +x keeps the assignment: across now runs along -z, behind along -x
	KT1_CHECK(s.SetGroupPose(group, 10, 20, 1, 0, 8));
	KT1_CHECK(s.held[1].x == 10 && s.held[1].z == 20 - 16 && s.held[1].across == 2);
	KT1_CHECK(s.held[2].x == 10 - 24 && s.held[2].z == 20 && s.held[2].behind == 3);
	KT1_CHECK(s.held[1].fx == 1 && !s.held[1].settledSet && s.groups[group].rz == -1);
	// a half turn (180) lays a new plan: refused, nothing changes
	KT1_CHECK(!s.SetGroupPose(group, 10, 20, -1, 0, 8));
	KT1_CHECK(s.groups[group].fx == 1);
	KT1_CHECK(State::RigidTurn(0, 1, 0.95f, -0.31f) == false);   // just over 108
	KT1_CHECK(State::RigidTurn(0, 1, 0.95f, -0.30f) == true);    // just under
	KT1_CHECK(!s.SetGroupPose(group, 10, 20, 1, 0, 8));                  // nothing new
}

KT1_CASE("FRM-CORE-FREESLOT", "FRM-001 v10: the spiral round a blocked slot, ring by ring; PosIsFree strict on both axes, per layer") {
	// requested (100, 200), mu 8: the first ring-1 probe is (-1, -1) cells out, (92, 192). Reserved at size 1 map
	// unit (spacing 8 elmos), that probe is taken, the next, (-1, 0) at (92, 200), is free (8 on z is not under 8);
	// a predicate that refuses everything finds nothing
	const Num mu = 8;
	std::vector<AssignedSlot> assigned;
	const FreeSlotFn isFree = [&assigned, mu](Num x, Num z) { return PosIsFree(assigned, x, z, 1, mu, false); };
	Num x = 0, z = 0;
	KT1_CHECK(FindFreeSlot(100, 200, mu, isFree, x, z));
	KT1_CHECK(x == 92 && z == 192);
	assigned.push_back({x, z, 1, false});
	KT1_CHECK(PosIsFree(assigned, 100, 192, 1, mu, false));    // 8 away on x: the spacing itself, free (strict)
	KT1_CHECK(!PosIsFree(assigned, 99, 192, 1, mu, false));    // 7 on x and 0 on z: inside on both axes
	KT1_CHECK(PosIsFree(assigned, 92, 192, 1, mu, true));      // an air candidate: the ground slot is another layer
	KT1_CHECK(FindFreeSlot(100, 200, mu, isFree, x, z));
	KT1_CHECK(x == 92 && z == 200);
	KT1_CHECK(!FindFreeSlot(100, 200, mu, [](Num, Num) { return false; }, x, z));
}

KT1_CASE("FRM-CORE-TAKESLOT", "MO3b: a unit whose own slot went to a unit before it looks for a free one too; no two units share a place") {
	// PARITY:faf-re CAiFormationInstance.cpp:4067-4090 asks for every unit, not only a blocked one. The first slot, (100, 200), cannot be stood on:
	// its unit gets the first spiral cell, (92, 192), which is the second unit's own slot; that one goes to the spiral's first cell round it
	const Num mu = 8;
	AssignedGrid assigned(mu * 4);
	const FreeSlotFn canStand = [](Num x, Num z) { return x != 100 || z != 200; };
	Num x = 0, z = 0;
	KT1_CHECK(TakeSlot(100, 200, 1, mu, canStand, assigned, x, z));
	KT1_CHECK(x == 92 && z == 192);
	KT1_CHECK(TakeSlot(92, 192, 1, mu, canStand, assigned, x, z));
	KT1_CHECK(x == 84 && z == 184);
	KT1_CHECK(TakeSlot(140, 200, 1, mu, canStand, assigned, x, z));   // free: its own slot
	KT1_CHECK(x == 140 && z == 200 && assigned.Size() == 3);
	KT1_CHECK(!TakeSlot(300, 300, 1, mu, [](Num, Num) { return false; }, assigned, x, z));
	KT1_CHECK(assigned.Size() == 3);                                  // no place: nothing noted
}

KT1_CASE("FRM-CORE-GUARD-DEFAULTS", "Q-FRM: with no guard table the ring runs on the built values {2, 6, 1.167, 2}") {
	const GuardValues d{};
	KT1_CHECK(d.firstRing == 2 && d.ringPlaces == 6);
	KT1_CHECK(d.squeeze == static_cast<Num>(1.167) && d.spacingExtra == 2);
}

KT1_CASE("FRM-LAYER-GROUPS", "03-035: ground and air planned apart, each its own leader; overlapping layers merge, air follows the ground leader at the slower speed") {
	// four tanks (speed 50) and two fliers (speed 200) that stand together, ordered to (0, 0): merged
	std::vector<Member> m;
	for (UnitId id = 1; id <= 4; ++id) m.push_back(Unit(id, Role::Front, id, 0, -40));
	for (UnitId id = 5; id <= 6; ++id) {
		Member a = Unit(id, Role::Front, id, 0, -40);
		a.fly = true;
		a.speed = 200;
		m.push_back(a);
	}
	LayerPlans lp;
	const bool merged = PlanLayers(m, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, lp);
	KT1_CHECK(lp.hasGround && lp.hasAir);
	KT1_CHECK_EQ(lp.ground.slots.size(), size_t(4));
	KT1_CHECK_EQ(lp.air.slots.size(), size_t(2));
	for (const Slot& s : lp.ground.slots) KT1_CHECK(s.id >= 1 && s.id <= 4);   // no flier in the ground grid
	for (const Slot& s : lp.air.slots) KT1_CHECK(s.id >= 5 && s.id <= 6);
	KT1_CHECK(lp.groundInfo.leader >= 1 && lp.groundInfo.leader <= 4);
	KT1_CHECK(merged && lp.merged);
	KT1_CHECK_EQ(lp.airInfo.leader, lp.groundInfo.leader);   // the fliers follow the ground leader
	KT1_CHECK(lp.airInfo.slowest == 50 && lp.groundInfo.slowest == 50);   // and keep the army's pace
	// PARITY (MO4b): the same fliers 100 map units away from the tanks keep their own leader and pace
	std::vector<Member> far = m;
	for (Member& f : far) if (f.fly) f.x += 800;
	LayerPlans lf;
	KT1_CHECK(!PlanLayers(far, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, lf));
	KT1_CHECK(lf.airInfo.leader >= 5 && lf.airInfo.slowest == 200 && lf.groundInfo.slowest == 50);
	// air alone: one layer, its own leader, nothing merged
	std::vector<Member> air(m.begin() + 4, m.end());
	LayerPlans la;
	KT1_CHECK(!PlanLayers(air, {0, 0, 0, 1, 0, 8}, Sf1(), Sf1Width, la));
	KT1_CHECK(!la.hasGround && la.hasAir && la.airInfo.leader >= 5 && la.airInfo.slowest == 200);
}

KT1_CASE("FRM-LANE-ATTACK", "03-036: a capped member that attacks leaves its lane; once the target clears and it moves off its slot it re-joins") {
	KT1_CHECK(LaneStepOf(true, false, false, true) == LaneStep::Keep);
	KT1_CHECK(LaneStepOf(true, false, true, true) == LaneStep::Leave);     // attacking: out of the formation
	KT1_CHECK(LaneStepOf(false, false, true, true) == LaneStep::Out);      // still attacking: stays out
	KT1_CHECK(LaneStepOf(false, false, false, true) == LaneStep::Rejoin);  // target clear, moving off its slot: back in
	KT1_CHECK(LaneStepOf(false, false, false, false) == LaneStep::Out);    // on its slot or stopped: nothing to pace
	KT1_CHECK(LaneStepOf(false, true, false, true) == LaneStep::Out);      // a queued cap waits for its order
	KT1_CHECK(!SameFormationLayer(1, 1, true, false) && SameFormationLayer(1, 1, false, false));
}

KT1_CASE("FRM-LANE-LEAD", "FRM-A2: a follower leaves for its target only once the lead has one; the lead leaves on its own") {
	KT1_CHECK(AttackLeavesLane(true, true, true, false));     // the lead: its own target is enough
	KT1_CHECK(!AttackLeavesLane(true, false, true, false));   // follower, lead has no target: stays in rank
	KT1_CHECK(AttackLeavesLane(true, false, true, true));     // lead has one: the follower leaves
	KT1_CHECK(AttackLeavesLane(true, false, false, false));   // lead gone: no wait
	KT1_CHECK(!AttackLeavesLane(false, false, true, true));   // no target of its own: nothing to leave for
}

KT1_CASE("FRM-LANE-RESUME", "03-036/041: all travellers can leave and resume, an uncapped click stays uncapped") {
	HoldRecord m;
	m.x = 100;
	KT1_CHECK(LaneStepOf(m, false, 0, 0, 1, 0, 8, 30) == LaneStep::Out);
	m.slowest = 30;
	m.capped = true;
	KT1_CHECK(LaneStepOf(m, true, 0, 0, 1, 0, 8, 30) == LaneStep::Leave);
	m.capped = false;
	KT1_CHECK(LaneStepOf(m, false, 0, 0, 0, 0, 8, 30) == LaneStep::Out);
	KT1_CHECK(LaneStepOf(m, false, 100, 0, 1, 0, 8, 30) == LaneStep::Out);
	KT1_CHECK(LaneStepOf(m, false, 0, 0, 1, 0, 8, 30) == LaneStep::Rejoin);
}

KT1_CASE("FRM-REPLAN-CENTRE", "03-047: slots paired again around the live centre; units the route swapped across trade slots, a second pass changes nothing") {
	// two front slots across -4 and +4 (unit 1 left, unit 2 right); on the way unit 1 drifted to x = +20, unit 2 to
	// x = -20 around the live centre (0, 0), right = +x: Assign pairs by across, so they trade
	std::vector<Slot> slots(2);
	slots[0].cat = slots[1].cat = Category::Front;
	slots[0].id = 1; slots[0].across = -4;
	slots[1].id = 2; slots[1].across = 4;
	std::vector<Member> m{Unit(1, Role::Front, 1, 20, 0), Unit(2, Role::Front, 2, -20, 0)};
	for (Member& u : m) u.cat = Category::Front;
	const std::vector<UnitId> changed = Replan(slots, m, 0, 0, 1, 0);
	KT1_CHECK_EQ(changed.size(), size_t(2));
	KT1_CHECK(slots[0].id == 2 && slots[1].id == 1);
	KT1_CHECK(Replan(slots, m, 0, 0, 1, 0).empty());
	KT1_CHECK(!ReplanDue(0, 0, 30) && !ReplanDue(89, 0, 30) && ReplanDue(90, 0, 30) && ReplanDue(190, 10, 30));
}

KT1_CASE("FRM-REPLAN-COLUMN", "03-047 FORM-SPACE: a small sideways drift in a column keeps each unit in its assigned rank") {
	std::vector<Slot> slots;
	std::vector<Member> members;
	for (int col = 0; col < 4; ++col) {
		for (int row = 0; row < 3; ++row) {
			const UnitId id = 3 * col + row + 1;
			const Num across = 4 * col - 6;
			slots.push_back({Category::Front, id, across, Num(4 * row)});
			members.push_back(Unit(id, Role::Front, 1, across * 8 - row, -32 * row));
			members.back().cat = Category::Front;
		}
	}
	KT1_CHECK(Replan(slots, members, 0, -32, 1, 0).empty());
	for (const auto& slot: slots) KT1_CHECK_EQ(slot.behind, Num(4 * ((slot.id - 1) % 3)));
}

KT1_CASE("FRM-REPLAN-PHASE", "03-047: each three-second boundary is caught once at every offset between lag visits") {
	for (const int fps: {10, 30}) {
		const int visit = fps / 5;
		for (int order = 0; order < visit; ++order) {
			int visits = 0;
			for (int frame = 0; frame < 7 * fps; frame += visit) {
				if (!ReplanDue(frame, order, fps, visit)) continue;
				const int due = order + ++visits * 3 * fps;
				KT1_CHECK(frame >= due && frame < due + visit);
			}
			KT1_CHECK(visits == 2);
		}
	}
}

KT1_CASE("FRM-GUARD-CONFIG", "03-045: custom shield shares are used when assigning guards to rings") {
	GuardValues values{1, 6, static_cast<Num>(1.17), 0};
	values.shieldHalfShare = 0;
	std::vector<RingPlace> places;
	Places(std::vector<Num>(12, 1), values, places);
	std::vector<GuardUnit> units;
	for (UnitId id = 1; id <= 12; ++id) units.push_back({id, static_cast<Num>(id), 0, 1, id == 1});
	const std::vector<GuardSlot> out = LayGuards(units, {}, 8, values, TRIG);
	KT1_CHECK(out.size() == 12 && OnPlaces(*SlotOfGuard(out, 1), places, {5}));
}

KT1_CASE("FRM-CAT-AA-SHIELD", "03-049: anti-air from the weapons (every one air-only), shields from the def; each its own category") {
	const uint32_t AIR = 1u << 3, LAND = 1u << 4;
	const std::vector<uint32_t> flak{AIR, AIR}, mixed{AIR, AIR | LAND}, none{}, any{0};
	KT1_CHECK(AntiAirByWeapons(flak, AIR));
	KT1_CHECK(!AntiAirByWeapons(mixed, AIR));   // one weapon hits ground: not AA
	KT1_CHECK(!AntiAirByWeapons(none, AIR));    // unarmed
	KT1_CHECK(!AntiAirByWeapons(any, AIR));     // no target restriction
	Member s = Unit(1, Role::Support, 1);
	s.shield = true;
	Member a = Unit(2, Role::Front, 2);
	a.antiAir = true;
	KT1_CHECK(CategoryOf(s) == Category::Shield && CategoryOf(a) == Category::AntiAir);
	KT1_CHECK(CategoryOf(Unit(3, Role::Front, 3)) == Category::Front);
}

KT1_CASE("FRM-CAT-SCOUT", "FRM-001-Q: a land scout is of the intel class, armed or not, and its place is behind the fronts") {
	KT1_CHECK(IntelByParams("", "0", false));     // a land scout
	KT1_CHECK(!IntelByParams("", "", false));     // any other land unit
	KT1_CHECK(!IntelByParams("", "0", true));     // an air scout keeps its class
	KT1_CHECK(IntelByParams("1", "", false) && !IntelByParams("0", "0", false));   // frm_intel decides when given

	// Case Q's group (SF-FRM-9): 3 front, 2 artillery, 2 support, 3 armed scouts; W = 5, step 4. Row 0 takes the fronts and
	// the artillery, row 1 the rest. As fronts, two of the scouts stood in row 0.
	std::vector<Member> m{Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Front, 1), Unit(4, Role::Artillery, 2),
	                      Unit(5, Role::Artillery, 2), Unit(6, Role::Support, 3), Unit(7, Role::Support, 3)};
	for (UnitId id = 8; id <= 10; ++id) {
		Member scout = Unit(id, Role::Front, 4);
		scout.intel = IntelByParams("", "0", false);
		KT1_CHECK(CategoryOf(scout) == Category::Intel);
		m.push_back(scout);
	}
	m = WithCats(m);
	std::vector<Slot> s;
	Slots(m, Kind::Line, LandFixture(), Sf1Width, s);
	KT1_CHECK_EQ(s.size(), size_t(10));
	for (const Slot& x: s) KT1_CHECK_EQ(x.behind, static_cast<Num>(x.id <= 5 ? 0 : 4));
	// at the played width of 8 the seven others fill row 0 but one place, which a scout takes as in the original's rows
	LayoutValues wide = LandFixture();
	wide.landA = {{-1, 8}};
	Slots(m, Kind::Line, wide, Sf1Width, s);
	for (const Slot& x: s) KT1_CHECK_EQ(x.behind, static_cast<Num>(x.id <= 8 ? 0 : 4));

	// an ordinary formation, no scout in it, keeps every place: the group's other seven, classed by the rule and left alone
	std::vector<Member> plain{Unit(1, Role::Front, 1), Unit(2, Role::Front, 1), Unit(3, Role::Front, 1), Unit(4, Role::Artillery, 2),
	                          Unit(5, Role::Artillery, 2), Unit(6, Role::Support, 3), Unit(7, Role::Support, 3)};
	std::vector<Member> ruled = plain;
	for (Member& x: ruled) x.intel = IntelByParams("", "", false);
	plain = WithCats(plain);
	ruled = WithCats(ruled);
	for (const LayoutValues& v: {LandFixture(), wide}) {
		std::vector<Slot> before, after;
		Slots(plain, Kind::Line, v, Sf1Width, before);
		Slots(ruled, Kind::Line, v, Sf1Width, after);
		KT1_CHECK_EQ(before.size(), size_t(7));
		KT1_CHECK_EQ(after.size(), before.size());
		for (size_t i = 0; i < before.size() && i < after.size(); ++i) {
			KT1_CHECK_EQ(after[i].id, before[i].id);
			KT1_CHECK_EQ(after[i].across, before[i].across);
			KT1_CHECK_EQ(after[i].behind, before[i].behind);
		}
	}
}

KT1_CASE("FRM-DS49-MERGED-GROUND-PACE", "DS-000049: merged ground and air layers both pace to the merged slowest (the original's one mSpeed)") {
	// Two ground at 4, one air at 2; merged, so 2 is held on every member. paceFactor 0.85 takes the law branch.
	SpeedValues speed;
	speed.paceFactor = Num(0.85);
	HoldRecord held;
	held.slowest = 2;
	const Num groundBase = LayerPaceBase(4, held.slowest);
	KT1_CHECK_EQ(groundBase, Num(2));
	KT1_CHECK_EQ(LayerPaceBase(2, held.slowest), Num(2));
	// at the reference lag both layers want 0.85 x 2, not 0.85 x 4 for the ground
	KT1_CHECK_EQ(TravelWant(10, 10, groundBase, 4, false, held, speed), LawWant(10, 10, 2, 4, false));
	KT1_CHECK_EQ(TravelWant(10, 10, LayerPaceBase(2, held.slowest), 2, true, held, speed), LawWant(10, 10, 2, 2, true));
	// controls: nothing held keeps the member's own speed; a held value above it changes nothing
	KT1_CHECK_EQ(LayerPaceBase(4, 0), Num(4));
	KT1_CHECK_EQ(LayerPaceBase(2, 4), Num(2));
}
