/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (parity row MO2b): a group sets off row by row, and the units ahead get the front row.
// Each expected value is worked by hand from the rule in Core/Formations/RowStart.h and Assign's comment.

#include <vector>

#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Formations/RowStart.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t SECOND = 30;   // frames

// a land block this many places wide, a place every 4 map units
LayoutValues BlockOfWidth(int32_t width) {
	LayoutValues F;
	F.hasBlocks = true;
	F.separation = static_cast<Num>(2.28);
	F.hasLand = true;
	F.landSteps = {{1, 4}, {5, 10}};
	F.landA = {{-1, width}};
	return F;
}
int32_t All(int32_t n) { return n; }   // rank width: one rank

Member Tank(UnitId id, Num x = 0, Num z = 0) {
	Member m;
	m.id = id;
	m.role = Role::Front;
	m.def = 1;
	m.footprint = 1;
	m.speed = 50;
	m.x = x;
	m.z = z;
	return m;
}
// two ranks of five, 4 map units apart (32 elmos): 1 to 5 at z = 0, 6 to 10 at z = 100; x rises with the id
std::vector<Member> TwoRanks() {
	std::vector<Member> m;
	for (UnitId id = 1; id <= 10; ++id) {
		const bool second = id > 5;
		m.push_back(Tank(id, static_cast<Num>(id - (second ? 8 : 3)) * 32, second ? 100 : 0));
	}
	return m;
}
const Slot& Of(const Plan& p, UnitId id) { return p.slots[static_cast<size_t>(id - 1)]; }   // MakePlan leaves them in id order

} // namespace

KT1_CASE("FRM-ROWS-LAND", "MO2b: twenty tanks in a block of eight set off in three rows") {
	std::vector<Member> m;
	for (UnitId id = 1; id <= 20; ++id) m.push_back(Tank(id));
	Plan p;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, BlockOfWidth(8), All, p);
	KT1_CHECK_EQ(p.slots.size(), size_t(20));
	int32_t inRow[3] = {0, 0, 0};
	for (const Slot& s: p.slots) {
		KT1_CHECK(s.startRow >= 0 && s.startRow < 3 && s.behind == static_cast<Num>(s.startRow) * 4);
		if (s.startRow >= 0 && s.startRow < 3) ++inRow[s.startRow];
	}
	KT1_CHECK(inRow[0] == 8 && inRow[1] == 8 && inRow[2] == 4);
}

KT1_CASE("FRM-ROWS-TIMING", "MO2b: row k sets off k seconds after it begins the order, once an order; the front row at once") {
	for (int32_t row = 1; row <= 3; ++row) {
		RowStart s;
		s.row = StartRow(row, false);
		KT1_CHECK(s.Waits());
		int32_t offAt = -1, times = 0;
		for (int32_t frame = 100; frame < 300; ++frame) {
			if (!s.Step(frame, SECOND)) continue;
			offAt = frame;
			++times;
		}
		KT1_CHECK_EQ(offAt, 100 + row * SECOND);
		KT1_CHECK_EQ(times, 1);
		KT1_CHECK(!s.Waits());
		s.Again();   // a patrol comes round to the same point
		KT1_CHECK(s.Waits() && !s.Step(500, SECOND) && !s.Step(499 + row * SECOND, SECOND) && s.Step(500 + row * SECOND, SECOND));
	}
	RowStart front;
	KT1_CHECK(!front.Waits() && !front.Step(100, SECOND));
}

KT1_CASE("FRM-ROWS-SHIPS", "MO2b: a naval block's rows count one and a half each, the whole part of the sum in seconds") {
	const int32_t seconds[] = {0, 1, 3, 4, 6};
	for (int32_t row = 0; row < 5; ++row) KT1_CHECK_EQ(StartRow(row, true), seconds[row]);
	LayoutValues F = BlockOfWidth(8);
	F.hasNaval = true;
	F.navalStepFraction = static_cast<Num>(1.75);
	F.navalStepAbsolute = 4;
	F.navalLineBreak = static_cast<Num>(0.5);
	F.navalA = {{-1, -1, 4, 2}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 10; ++id) {   // rows of 4, 4 and 2
		m.push_back(Tank(id));
		m.back().footprint = 2;
		m.back().water = true;
	}
	Plan p;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, F, All, p);
	int32_t first = 0, second = 0, third = 0;
	for (const Slot& s: p.slots) {
		first += s.startRow == 0;
		second += s.startRow == 1;
		third += s.startRow == 3;
	}
	KT1_CHECK(first == 4 && second == 4 && third == 2);
}

KT1_CASE("FRM-ROWS-AIR", "MO2b, the opposite case: sixty interceptors all set off at once") {
	std::vector<Member> m;
	for (UnitId id = 1; id <= 60; ++id) {
		m.push_back(Tank(id));
		m.back().fly = true;
		m.back().airPriority = 0;
	}
	Plan p;
	MakePlan(m, {0, 0, 0, 1, 0, 8}, BlockOfWidth(8), All, p);
	KT1_CHECK_EQ(p.slots.size(), size_t(60));
	for (const Slot& s: p.slots) KT1_CHECK_EQ(s.startRow, 0);
}

KT1_CASE("FRM-ROWS-PAIR-AHEAD", "MO2b: the units ahead get the front row, each the place nearest to it, and the front row's middle leads") {
	// Units from their mean, map units: across -8..8, ahead -6.25 (1 to 5) and 6.25 (6 to 10). Places from theirs: across -8..8,
	// ahead 2 (front row) and -2. A place's nearest unit is the one of its own column and rank: 4.25 away, the next column's 5.8.
	Plan p;
	MakePlan(TwoRanks(), {0, 800, 0, 1, 0, 8, 0, 1}, BlockOfWidth(5), All, p);
	KT1_CHECK_EQ(p.slots.size(), size_t(10));
	for (UnitId id = 1; id <= 5; ++id) KT1_CHECK(Of(p, id).startRow == 1 && Of(p, id).behind == 4 && Of(p, id).across == static_cast<Num>(id - 3) * 4);
	for (UnitId id = 6; id <= 10; ++id) KT1_CHECK(Of(p, id).startRow == 0 && Of(p, id).behind == 0 && Of(p, id).across == static_cast<Num>(id - 8) * 4);
	KT1_CHECK_EQ(LeaderOf(p.slots), static_cast<UnitId>(8));
}

KT1_CASE("FRM-ROWS-LEADER-MIDDLE", "MO2b: in a row laid from its left end the unit in the middle leads, of two middle ones the left one") {
	// the row of four: places at -6, -2, 2, 6, each unit behind its own. Filled from the ends in: 6, then 2 before -6 (both 4 from
	// the middle place, -2), then -2
	LayoutValues four;
	four.hasRow = true;
	four.rowCount = 4;
	four.rowSlotX = {static_cast<Num>(-1.5), static_cast<Num>(-0.5), static_cast<Num>(0.5), static_cast<Num>(1.5)};
	four.rowSteps = {{1, 4}, {5, 10}};
	std::vector<Member> m;
	for (UnitId id = 1; id <= 4; ++id) m.push_back(Tank(id, static_cast<Num>(2 * id - 5) * 16));
	Plan p;
	MakePlan(m, {0, 800, 0, 1, 0, 8, 0, 1}, four, All, p);
	KT1_CHECK_EQ(p.slots.size(), size_t(4));
	for (UnitId id = 1; id <= 4; ++id) KT1_CHECK(Of(p, id).behind == 0 && Of(p, id).across == static_cast<Num>(2 * id - 5) * 2);
	KT1_CHECK_EQ(LeaderOf(p.slots), static_cast<UnitId>(2));
	KT1_CHECK(Of(p, 4).leaderPriority == 1 && Of(p, 3).leaderPriority == 2 && Of(p, 1).leaderPriority == 3 && Of(p, 2).leaderPriority == 4);

	// a rank of seven with one behind it: the fourth of the rank leads
	LayoutValues line;
	line.spacingExtra = 3;
	std::vector<Member> r;
	for (UnitId id = 1; id <= 7; ++id) r.push_back(Tank(id, static_cast<Num>(id - 4) * 32, 32));
	r.push_back(Tank(8, 0, 0));
	Plan q;
	MakePlan(r, {0, 800, 0, 1, 0, 8, 0, 1}, line, [](int32_t) { return 7; }, q);
	KT1_CHECK_EQ(q.slots.size(), size_t(8));
	for (UnitId id = 1; id <= 7; ++id) KT1_CHECK(Of(q, id).behind == 0 && Of(q, id).across == static_cast<Num>(id - 4) * 4);
	KT1_CHECK(Of(q, 8).behind == 4 && Of(q, 8).across == 0);
	KT1_CHECK_EQ(LeaderOf(q.slots), static_cast<UnitId>(4));
}

KT1_CASE("FRM-ROWS-PAIR-TURNED", "MO2b: a group sent less than 108 degrees to the side keeps its own front row; sent back, its rear row leads") {
	// facing +z, sent to +x (90 degrees): its places are taken along its own facing, so they are those of the case above
	Plan side;
	MakePlan(TwoRanks(), {800, 0, 1, 0, 0, 8, 0, 1}, BlockOfWidth(5), All, side);
	for (UnitId id = 1; id <= 10; ++id) KT1_CHECK_EQ(Of(side, id).startRow, id <= 5 ? 1 : 0);
	KT1_CHECK(Of(side, 6).across == -8 && Of(side, 10).across == 8);
	KT1_CHECK_EQ(LeaderOf(side.slots), static_cast<UnitId>(8));
	// sent to -z (180 degrees): as it stands, so 1 to 5 are ahead now, and right is -x
	Plan back;
	MakePlan(TwoRanks(), {0, -800, 0, -1, 0, 8, 0, 1}, BlockOfWidth(5), All, back);
	for (UnitId id = 1; id <= 10; ++id) KT1_CHECK_EQ(Of(back, id).startRow, id <= 5 ? 0 : 1);
	KT1_CHECK(Of(back, 1).across == 8 && Of(back, 5).across == -8);
	KT1_CHECK_EQ(LeaderOf(back.slots), static_cast<UnitId>(3));
}

KT1_CASE("FRM-ROWS-PATROL", "MO2b: each leg of a patrol waits afresh, the one that queues up again too") {
	State s;
	const int32_t a = s.NewGroup(0, 1), b = s.NewGroup(0, 1);
	s.held[1].group = a;
	s.held[1].start.row = 2;
	KT1_CHECK(!s.held[1].start.Step(10, SECOND) && s.held[1].start.Step(70, SECOND));
	HoldRecord leg;
	leg.group = b;
	leg.start.row = 1;
	s.next[1] = {leg};
	KT1_CHECK(s.TakePatrolLeg(1, 0));
	KT1_CHECK(s.held[1].group == b && s.held[1].start.Waits() && !s.held[1].start.begun);
	KT1_CHECK(s.next[1].size() == 1 && s.next[1][0].group == a && s.next[1][0].start.Waits() && !s.next[1][0].start.begun);
}

KT1_CASE("FRM-ROWS-SAVE", "MO2b: a wait under way goes through a save; a version 8 hold has none") {
	HoldRecord m;
	m.x = 12;
	m.group = 7;
	m.slowest = 50;
	m.start.row = 3;
	KT1_CHECK(!m.start.Step(400, SECOND));
	Writer w;
	WalkOut out(w);
	out(m);
	Reader bytes(w.Bytes());
	WalkIn in(bytes, SAVE_VERSION);
	HoldRecord t;
	in(t);
	KT1_CHECK(in.Ok() && bytes.AtEnd() && t.group == 7 && t.start.row == 3 && t.start.begun && !t.start.over);
	KT1_CHECK(!t.start.Step(489, SECOND) && t.start.Step(490, SECOND));

	Writer old;   // the version 8 record, field by field
	WalkOut before(old);
	before(m.x, m.z, m.across, m.behind, m.fx, m.fz, m.front, m.queued, m.order, m.capped, m.capPending, m.retries, m.retryAt,
	       m.settledSet, m.settled, m.boostSet, m.boost, m.group, m.slowest);
	Reader oldBytes(old.Bytes());
	WalkIn oldIn(oldBytes, SAVE_VERSION_NO_ROWS);
	HoldRecord v8;
	oldIn(v8);
	KT1_CHECK(oldIn.Ok() && oldBytes.AtEnd() && v8.x == 12 && v8.group == 7 && v8.slowest == 50 && !v8.start.Waits());
}

KT1_CASE("FRM-REACH-SAVE", "FRM-006 R9: a group's reach goes through a save, so its order ends at the same step; a version 10 save has none") {
	LeadState lead;
	lead.form = true;
	lead.reach = 96;
	lead.counted = {3};
	Writer w;
	WalkOut out(w);
	out(lead);
	Reader bytes(w.Bytes());
	WalkIn in(bytes, SAVE_VERSION);
	LeadState t;
	in(t);
	KT1_CHECK(in.Ok() && bytes.AtEnd() && t.form && t.reach == 96 && t.counted == lead.counted);

	Writer old;   // the version 10 record, field by field
	WalkOut before(old);
	before(lead.form, lead.priority, lead.arrived, lead.follows, lead.formed, lead.counted);
	Reader oldBytes(old.Bytes());
	WalkIn oldIn(oldBytes, SAVE_VERSION_NO_REACH);
	LeadState v10;
	oldIn(v10);
	KT1_CHECK(oldIn.Ok() && oldBytes.AtEnd() && v10.form && v10.reach == 0 && v10.counted == lead.counted);
}

KT1_CASE("FRM-GUARD-SAVE", "IN2: the guard formations go through a save; a version 9 save has none") {
	State s;
	GuardForm& form = s.forms[4];
	form.guards = {7, 9};
	form.heading = 1;
	form.ground = {{7, 1, 2, static_cast<Num>(0.5), 30, 40}};
	form.air = {{9, 0, 2, 0, 50, 60}};
	Writer w;
	WalkOut out(w);
	out(s);
	Reader bytes(w.Bytes());
	WalkIn in(bytes, SAVE_VERSION);
	State t;
	in(t);
	KT1_CHECK(in.Ok() && bytes.AtEnd() && t.forms.size() == 1 && t.forms[4].guards == form.guards && t.forms[4].heading == 1);
	KT1_CHECK(t.forms[4].ground[0].turn == static_cast<Num>(0.5) && t.forms[4].air[0].unit == 9 && t.forms[4].air[0].z == 60);

	Writer old;
	WalkOut before(old);
	s.WalkNoForms(before);
	Reader oldBytes(old.Bytes());
	WalkIn oldIn(oldBytes, SAVE_VERSION_NO_FORMS);
	State v9;
	v9.WalkNoForms(oldIn);
	KT1_CHECK(oldIn.Ok() && oldBytes.AtEnd() && v9.forms.empty());
}
