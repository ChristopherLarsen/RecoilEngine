/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (LUA-FREE S15): the layout (gamedata/frm_layout.lua), the hold (frm_formations.lua) and the
// guard rings (frm_guard.lua, frm_guard_rings.lua). Each expected value is worked by hand from the Lua named in the case
// text; the working is in the comment above the checks.

#include <algorithm>
#include <vector>

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Core/Formations/GuardRings.h"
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

KT1_CASE("FRM-CORE-HOLD", "frm_formations.lua: which order ends a hold, the speed cap and the route direction") {
	HoldRecord h;
	h.x = 100;
	h.z = 100;
	// REWRITE = 4 * 8 = 32 elmos: a gadget's goal 30 off keeps the hold, 33 off ends it; any player order ends it
	KT1_CHECK(!OrderEndsHold(true, true, 130, 100, h, 8, false));
	KT1_CHECK(OrderEndsHold(true, true, 133, 100, h, 8, false));
	KT1_CHECK(OrderEndsHold(true, true, 101, 100, h, 8, true));
	KT1_CHECK(!OrderEndsHold(false, true, 900, 100, h, 8, true));
	KT1_CHECK(CapOnMove(true, 2, false, 30, 50) && !CapOnMove(true, 1, false, 30, 50) && !CapOnMove(true, 2, true, 30, 50));
	KT1_CHECK(!CapOnMove(false, 2, false, 30, 50) && !CapOnMove(true, 2, false, 50, 50));
	// centre (0/2 + 100/2, 0) = (50, 0), destination (50, 100): rl 100, direction (0, 1)
	std::vector<Member> m = {Unit(1, Role::Front, 1, 0, 0), Unit(2, Role::Front, 1, 100, 0)};
	Num dx = 9, dz = 9;
	RouteDirection(m, 50, 100, dx, dz);
	KT1_CHECK(dx == 0 && dz == 1);
	RouteDirection(m, 50, 0, dx, dz);   // rl 0 <= 1: no direction
	KT1_CHECK(dx == 0 && dz == 0);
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

KT1_CASE("FRM-CORE-RINGS", "FRM-005 v1 R3 on SF-FRM-5 (cases A, B): ring 1 holds 4 at 2, ring 2 4 at 4; 5 units squeeze into ring 1") {
	// P = { 1, 4, 1.5, 1 }, footprint 1: step 2. 8 units: 8 < 1.5 * 4 no -> take 4 (0, 90, 180, 270 at 2); 4 < 1.5 * 8 -> take 4 at 4
	const GuardValues P{1, 4, static_cast<Num>(1.5), 1};
	std::vector<RingPlace> out;
	const std::vector<Num> eight(8, 1), five(5, 1);
	Places(eight, P, out);
	KT1_CHECK_EQ(out.size(), size_t(8));
	KT1_CHECK((out[0] == RingPlace{1, 2, 0}) && (out[3] == RingPlace{1, 2, 270}) && (out[4] == RingPlace{2, 4, 0}) && (out[7] == RingPlace{2, 4, 270}));
	Places(five, P, out);   // 5 < 6: all five, 72 degrees apart
	KT1_CHECK(out.size() == 5 && (out[1] == RingPlace{1, 2, 72}) && (out[4] == RingPlace{1, 2, 288}));
	Places(std::vector<Num>(1, 1), P, out);
	KT1_CHECK(out.empty() && !RingsWanted(1) && RingsWanted(2));
	// base footprint: {1,1,2,2,2,3}: share 2, 1 has 2 -> 1; {3,3,3,1}: share 2, 1 has 1, 3 has 3 -> 3
	KT1_CHECK_EQ(BaseFootprint(std::vector<Num>{1, 1, 2, 2, 2, 3}), static_cast<Num>(1));
	KT1_CHECK_EQ(BaseFootprint(std::vector<Num>{3, 3, 3, 1}), static_cast<Num>(3));
}

KT1_CASE("FRM-CORE-RINGPICK", "frm_guard_rings.lua: in id order each unit takes the nearest free place, the first on a tie") {
	// places at (16,0), (0,16), (-16,0), (0,-16) around (0,0) (distance 2 * 8). Unit 1 at (-20,0): place 2. Unit 2 at (-20,1):
	// (0,16) 400 + 225 = 625 beats (0,-16) 689 and (16,0) 1297: place 1. Unit 3 at (0,0): 256 to both left, first: place 0.
	// Unit 4: place 3. Unit 5: none.
	const std::vector<RingPlace> places = {{1, 2, 0}, {1, 2, 90}, {1, 2, 180}, {1, 2, 270}};
	const std::vector<Num> c = {1, 0, -1, 0}, s = {0, 1, 0, -1};
	const std::vector<GuardUnit> units = {{1, -20, 0}, {2, -20, 1}, {3, 0, 0}, {4, 5, 5}, {5, 0, 0}};
	std::vector<GuardPlace> out;
	ChoosePlaces(places, c, s, 0, 0, units, 8, out);
	KT1_CHECK(out[0].place == 2 && out[0].dx == -16 && out[0].dz == 0);
	KT1_CHECK(out[1].place == 1 && out[1].dz == 16);
	KT1_CHECK(out[2].place == 0 && out[2].dx == 16);
	KT1_CHECK(out[3].place == 3 && out[3].dz == -16);
	KT1_CHECK(out[4].place == -1);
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

KT1_CASE("FRM-TYPE-GUARD", "FRM-001 v10 guard rings: the second ring always takes shields, stepped two apart; shield units take exactly those places") {
	// ring_places 6, squeeze 1.17: 12 places, ring 1 indices 0-5, ring 2 (squeezed) 6-11. Ring 1: 3 shields is under
	// both pool shares (0.193 / 0.133 of 12 + 6 + 6.1), so none; ring 2 always qualifies for half: min(3, 3) = 3,
	// stepped every 6/3 = 2 places from index 7: 7, 9, 11.
	const GuardValues G{1, 6, static_cast<Num>(1.17), 0};
	std::vector<RingPlace> places;
	Places(std::vector<Num>(12, 1), G, places);
	KT1_CHECK_EQ(places.size(), size_t(12));
	std::vector<int32_t> designated;
	ShieldIndices(places, 3, G, designated);
	KT1_CHECK_EQ(designated.size(), size_t(3));
	bool inRing2 = false;
	for (const int32_t d: designated) inRing2 = inRing2 || places[static_cast<size_t>(d)].ring == 2;
	KT1_CHECK(inRing2);
	for (size_t i = 1; i < designated.size(); ++i)
		if (places[static_cast<size_t>(designated[i])].ring == places[static_cast<size_t>(designated[i - 1])].ring)
			KT1_CHECK(designated[i] - designated[i - 1] >= 2);
	const std::vector<Num> c(12, 1), sn(12, 0);   // every place at (distance * mu, 0): ring 1 nearer than ring 2
	std::vector<GuardUnit> units;
	for (UnitId id = 1; id <= 12; ++id) units.push_back({id, 0, 0, id >= 10});
	std::vector<GuardPlace> out;
	ChoosePlaces(places, c, sn, 0, 0, units, 8, out);
	KT1_CHECK_EQ(out.size(), size_t(12));
	for (const GuardPlace& g: out) {
		const bool designatedPlace = std::find(designated.begin(), designated.end(), g.place) != designated.end();
		if (g.unit >= 10) KT1_CHECK(designatedPlace);
		else KT1_CHECK(!designatedPlace);
	}
}
