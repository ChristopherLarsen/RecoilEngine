/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (LUA-FREE S15): the layout (gamedata/frm_layout.lua), the hold (frm_formations.lua) and the
// guard rings (frm_guard.lua, frm_guard_rings.lua). Each expected value is worked by hand from the Lua named in the case
// text; the working is in the comment above the checks.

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
	// Row 2 is fresh: one unit left of even parity shortens it to 3, and id 6 takes its centre col 1 (-2/8).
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
	KT1_CHECK(Find(s, 6)->across == -2 && Find(s, 6)->behind == 8);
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
