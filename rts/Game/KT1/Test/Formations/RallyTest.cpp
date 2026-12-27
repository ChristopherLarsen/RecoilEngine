/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core cases (LUA-FREE S15): factory rally and exit (ord_rally.lua, fac_exit.lua) and factory guard
// (fac_guard.lua). Each expected value is worked by hand from the Lua named in the case text.

#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Rally/FactoryGuard.h"
#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Rally;

namespace {

RallyOrder Point(Kind k, Num x, Num z) {
	RallyOrder o;
	o.kind = k;
	o.point = true;
	o.x = x;
	o.z = z;
	return o;
}

AllowFacts FactoryAt(Kind k, int32_t params, Num px, Num pz) {
	AllowFacts f;
	f.factory = true;
	f.kind = k;
	f.numParams = params;
	f.px = px;
	f.pz = pz;
	f.hasPosition = true;
	f.fx = 100;
	f.fz = 100;
	f.xsize = 6;
	f.zsize = 4;
	return f;
}

} // namespace

KT1_CASE("RALLY-CORE-LIST", "ord_rally.lua Set: without Shift replaces, with Shift adds; Clear empties") {
	RallyList l;
	for (int i = 0; i < 20; ++i) l.Set(Point(Kind::Move, static_cast<Num>(i), 0), true);
	KT1_CHECK_EQ(l.Orders().size(), size_t(20));
	KT1_CHECK(l.Orders()[19].x == 19);
	l.Set(Point(Kind::Patrol, 7, 8), false);
	KT1_CHECK(l.Orders().size() == 1 && l.Orders()[0].kind == Kind::Patrol);
	l.Clear();
	KT1_CHECK(l.Orders().empty());
}

KT1_CASE("RALLY-CORE-LONG", "DS-000201: a factory's rally takes orders while it holds 500 or fewer, as the original's queue") {
	RallyList l;
	for (int i = 0; i < 510; ++i) l.Set(Point(Kind::Move, static_cast<Num>(i), 0), true);
	KT1_CHECK_EQ(l.Orders().size(), size_t(501));
	KT1_CHECK_EQ(RallyList::MaxOrders(), 501);
	KT1_CHECK(l.Orders()[16].x == 16 && l.Orders()[500].x == 500);
}

KT1_CASE("RALLY-EDIT-MOVE-DELETE", "audit-waypoint-editing W2, W3: a rally node moves in place (point orders only) or is removed; the rest keep their order") {
	RallyList l;
	l.Set(Point(Kind::Move, 1, 1), true);
	l.Set(Point(Kind::Patrol, 2, 2), true);
	RallyOrder guard;
	guard.kind = Kind::Guard;
	guard.point = false;
	guard.target = 9;
	l.Set(guard, true);
	KT1_CHECK(l.Move(1, 5, 0, 6));
	KT1_CHECK(l.Orders()[1].x == 5 && l.Orders()[1].z == 6 && l.Orders()[1].kind == Kind::Patrol);
	KT1_CHECK(!l.Move(2, 5, 0, 6));            // a guard on a unit has no point
	KT1_CHECK(!l.Move(3, 5, 0, 6) && !l.Move(-1, 5, 0, 6));
	KT1_CHECK(l.Remove(0));
	KT1_CHECK_EQ(l.Orders().size(), size_t(2));
	KT1_CHECK(l.Orders()[0].kind == Kind::Patrol && l.Orders()[1].kind == Kind::Guard);
	KT1_CHECK(!l.Remove(2));
}

KT1_CASE("RALLY-COPY-FACTORY", "audit-waypoint-editing W5: copy orders from a factory gives each target factory its rally points, guards left out") {
	std::vector<RallyOrder> src{Point(Kind::Move, 1, 1), Point(Kind::Patrol, 2, 2)};
	RallyOrder guard;
	guard.kind = Kind::Guard;
	guard.point = false;
	guard.target = 9;
	src.insert(src.begin() + 1, guard);
	const auto plan = CopyRallyPlan(src, {4, 5}, false);
	KT1_CHECK_EQ(plan.size(), size_t(4));
	KT1_CHECK(plan[0] == (RallyCopy{4, 0, false}) && plan[1] == (RallyCopy{4, 2, true}));
	KT1_CHECK(plan[2] == (RallyCopy{5, 0, false}) && plan[3] == (RallyCopy{5, 2, true}));
	const auto queued = CopyRallyPlan(src, {4}, true);
	KT1_CHECK(queued.size() == 2 && queued[0].add && queued[1].add);
	KT1_CHECK(CopyRallyPlan(std::vector<RallyOrder>{guard}, {4}, false).empty());
}

KT1_CASE("RALLY-CORE-ALLOW", "ord_rally.lua AllowCommand: what a factory keeps as rally and what it passes on") {
	// half footprint = (24, 16) round (100, 100): (124, 100) is inside, (124.5, 100) outside
	KT1_CHECK(AllowRally(FactoryAt(Kind::Move, 3, 500, 500)) == Allow::Keep);
	KT1_CHECK(AllowRally(FactoryAt(Kind::Move, 3, 124, 100)) == Allow::Pass);
	KT1_CHECK(AllowRally(FactoryAt(Kind::Fight, 3, static_cast<Num>(124.5), 100)) == Allow::Keep);
	KT1_CHECK(AllowRally(FactoryAt(Kind::Other, 3, 500, 500)) == Allow::Pass);
	KT1_CHECK(AllowRally(FactoryAt(Kind::Move, 1, 0, 0)) == Allow::Pass);         // a move without a point
	AllowFacts g = FactoryAt(Kind::Guard, 1, 0, 0);
	KT1_CHECK(AllowRally(g) == Allow::Pass);                                       // no valid target
	g.targetValid = true;
	KT1_CHECK(AllowRally(g) == Allow::Keep);                                       // a rally guard on a unit
	g.targetFactory = true;
	KT1_CHECK(AllowRally(g) == Allow::Pass);                                       // FAC-002 R10: a player's assist
	g.fromLua = true;
	KT1_CHECK(AllowRally(g) == Allow::Keep);                                       // a script's stays a rally order
	AllowFacts n = FactoryAt(Kind::Move, 3, 500, 500);
	n.factory = false;
	KT1_CHECK(AllowRally(n) == Allow::Pass);
}

KT1_CASE("RALLY-DOCK-FOOTPRINT", "03-031 a rally just beyond a rectangular dock's short side works in either facing") {
	AllowFacts dock = FactoryAt(Kind::Move, 3, 100, 120);
	KT1_CHECK(AllowRally(dock) == Allow::Keep);
	dock.pz = 116;
	KT1_CHECK(AllowRally(dock) == Allow::Pass);
	dock.xsize = 4;
	dock.zsize = 6;
	dock.pz = 120;
	KT1_CHECK(AllowRally(dock) == Allow::Pass);
	dock.px = 80;
	KT1_CHECK(AllowRally(dock) == Allow::Keep);
}

KT1_CASE("RALLY-CORE-EXIT", "FAC-002 v7 R8, no rally: to the footprint edge on the side nearest the default rally (east on a tie), then to the default rally; then R10's rest point") {
	// south-facing factory at (1000, 1000): default rally 5 * 8 ahead = (1000, 1040), a tie: east. 1: (1000 + 2.5 * 8, 1000), internal,
	// not queued. 2: (1000, 1040), queued, not internal. Rest factory at (2000, 500) facing east: (2032, 500 - 31.2), as before.
	GroundExitFacts f;
	f.fx = 1000;
	f.fz = 1000;
	f.facing = 0;
	f.facXsize = 8;
	f.facZsize = 8;
	f.unitXsize = 2;
	f.unitZsize = 3;
	f.exitSide = static_cast<Num>(3.9);
	f.exitFwd = 4;
	std::vector<ExitOrder> out;
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0].order.x == 1020 && out[0].order.z == 1000 && out[0].internal && !out[0].shift);
	KT1_CHECK(out[1].order.x == 1000 && out[1].order.z == 1040 && out[1].shift && !out[1].internal);
	f.facing = 3;   // west: the rally lies west, so the west side, straight out
	GroundExit(f, out);
	KT1_CHECK(out[0].order.x == 980 && out[0].order.z == 1000 && out[1].order.x == 960 && out[1].order.z == 1000);
	f.facing = 0;
	f.rest = true;
	f.restX = 2000;
	f.restZ = 500;
	f.restFacing = 1;
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(3));
	const Num side = static_cast<Num>(3.9) * 8;
	KT1_CHECK(out[2].order.x == 2032 && out[2].order.z == 500 + (-1) * side && !out[2].internal);
}

KT1_CASE("RALLY-CORE-EXITRALLY", "ord_rally.lua GroundExit with a rally: R3d's exit point first (no front step, F1); rally orders after") {
	// land points (3, 0), (-3, 0): (1024, 1000) is nearest a rally at (1500, 1000) and lies 0 ahead: kept (ECO-012 v13 case O)
	GroundExitFacts f;
	f.fx = 1000;
	f.fz = 1000;
	f.facXsize = 8;
	f.facZsize = 8;
	f.unitXsize = 2;
	f.unitZsize = 3;
	f.exitSide = 4;
	f.exitFwd = 4;
	const std::vector<ExitPoint> land = {{3, 0}, {-3, 0}};
	RallyOrder guard;
	guard.kind = Kind::Guard;
	guard.point = false;
	guard.target = 77;
	const std::vector<RallyOrder> rally = {Point(Kind::Move, 1500, 1000), guard, Point(Kind::Patrol, 1600, 1000)};
	const bool valid[] = {true, false, true};
	f.points = land;
	f.rally = rally;
	f.guardValid = valid;
	std::vector<ExitOrder> out;
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(3));   // the side point, move, patrol (the guard's target is gone)
	KT1_CHECK(out[0].internal && !out[0].shift && out[0].order.x == 1024 && !out[1].internal && out[1].order.x == 1500 && out[2].order.kind == Kind::Patrol);
	// naval points (-2.5, -8), (-2.5, 8): (980, 936) and (980, 1064); a rally at (1000, 3000) takes (980, 1064), 64 ahead > 48
	const std::vector<ExitPoint> naval = {{static_cast<Num>(-2.5), -8}, {static_cast<Num>(-2.5), 8}};
	const std::vector<RallyOrder> far = {Point(Kind::Move, 1000, 3000)};
	f.points = naval;
	f.rally = far;
	f.guardValid = {};
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0].order.x == 980 && out[0].order.z == 1064 && out[0].internal && !out[0].shift);
	KT1_CHECK(!out[1].internal && out[1].shift && out[1].order.z == 3000);
	// no exit points: the step out of the front is kept (internal), then the rally
	f.points = {};
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0].internal && out[0].order.x == 1000 && out[0].order.z > 1000 && out[1].order.z == 3000);
}

KT1_CASE("RALLY-DS84-PATROL-FIRST", "DS-000084: a rally that begins with Patrol loops from the factory, not the exit side point") {
	GroundExitFacts f;
	f.fx = 1000;
	f.fz = 1000;
	f.facXsize = f.facZsize = 8;
	f.unitXsize = f.unitZsize = 3;
	f.exitSide = f.exitFwd = 4;
	const std::vector<ExitPoint> land = {{3, 0}, {-3, 0}};
	const std::vector<RallyOrder> patrol = {Point(Kind::Patrol, 1500, 1000), Point(Kind::Patrol, 1600, 1200)};
	f.points = land;
	f.rally = patrol;
	std::vector<ExitOrder> out;
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(4));   // side point, the start, A, B
	if (out.size() != 4) return;
	KT1_CHECK(out[0].internal && out[0].order.x == 1024 && !out[0].anchor);
	KT1_CHECK(out[1].anchor && out[1].shift && !out[1].internal && out[1].order.kind == Kind::Patrol);
	KT1_CHECK(out[1].order.x == 1000 && out[1].order.z == 1000);
	KT1_CHECK(!out[2].anchor && out[2].order.x == 1500 && !out[3].anchor && out[3].order.x == 1600);
	// an assisting factory's product inherits the assisted factory's rally: its loop starts there
	f.rest = true;
	f.restX = 1200;
	f.restZ = 900;
	GroundExit(f, out);
	KT1_CHECK(out.size() == 4 && out[1].anchor && out[1].order.x == 1200 && out[1].order.z == 900);
	f.rest = false;
	// Move first: the loop starts at the move's point as before (ORD-004 R16), no start of its own here
	const std::vector<RallyOrder> move = {Point(Kind::Move, 1500, 1000), Point(Kind::Patrol, 1600, 1200)};
	f.rally = move;
	GroundExit(f, out);
	KT1_CHECK(out.size() == 3 && !out[0].anchor && !out[1].anchor && !out[2].anchor);
}

KT1_CASE("RALLY-CORE-EXITRALLY-FACING", "playtest bug 32 (owner 2026-12-26): with a rally, the unit goes to the exit point at a ramp of the building, which turn with it; the nearest to the rally") {
	GroundExitFacts f;
	f.fx = 1000;
	f.fz = 1000;
	f.facXsize = 8;
	f.facZsize = 8;
	f.unitXsize = 2;
	f.unitZsize = 3;
	f.exitSide = 4;
	f.exitFwd = 4;
	const std::vector<ExitPoint> land = {{3, 0}, {-3, 0}};
	const std::vector<RallyOrder> east = {Point(Kind::Move, 1500, 1000)};
	const std::vector<RallyOrder> west = {Point(Kind::Move, 500, 1000)};
	f.points = land;
	std::vector<ExitOrder> out;
	for (int32_t facing = 0; facing < 4; facing += 2) {   // facing south or north: the ramps lie east and west
		f.facing = facing;
		f.rally = east;
		GroundExit(f, out);
		KT1_CHECK(out[0].internal && out[0].order.x == 1024 && out[0].order.z == 1000);
		f.rally = west;
		GroundExit(f, out);
		KT1_CHECK(out[0].internal && out[0].order.x == 976 && out[0].order.z == 1000);
	}
	const std::vector<RallyOrder> north = {Point(Kind::Move, 1200, 500)};
	const std::vector<RallyOrder> south = {Point(Kind::Move, 1200, 1500)};
	for (int32_t facing = 1; facing < 4; facing += 2) {   // facing east or west: north and south
		f.facing = facing;
		f.rally = north;
		GroundExit(f, out);
		KT1_CHECK(out[0].internal && out[0].order.x == 1000 && out[0].order.z == 976);
		f.rally = south;
		GroundExit(f, out);
		KT1_CHECK(out[0].internal && out[0].order.x == 1000 && out[0].order.z == 1024);
	}
}

KT1_CASE("RALLY-CORE-EXIT-F1", "F1: a player rally straight ahead gives no backward leg (FAF 3840 P1: side point, then the rally)") {
	// south-facing T1 land factory at (1000, 1000), depth 8 squares = 64; side points (3, 0), (-3, 0); rally A = O + (D/2 + 2D) forward
	GroundExitFacts f;
	f.fx = 1000;
	f.fz = 1000;
	f.facXsize = 8;
	f.facZsize = 8;
	f.unitXsize = 3;
	f.unitZsize = 3;
	f.exitSide = 4;
	f.exitFwd = 4;
	const std::vector<ExitPoint> land = {{3, 0}, {-3, 0}};
	const std::vector<RallyOrder> rally = {Point(Kind::Move, 1000, 1000 + 32 + 128)};
	f.points = land;
	f.rally = rally;
	std::vector<ExitOrder> out;
	GroundExit(f, out);
	// KT1-FACTORY-FINAL (Codex pilot 2026-12-18): FAF 3840 P1 gives two orders (side point, rally) and 0.045 D backward travel;
	// KT1 before the fix gave three (forward step, side point, rally) and 0.316 D. Backward travel along the order goals, from
	// the build point, in factory depths D = 64, must stay within FAF's 0.045 D (KT1 before: over 0.5 D on goals, 0.316 D sampled)
	KT1_CHECK_EQ(out.size(), size_t(2));   // FAF: no third order observed
	const Num depth = 64;
	Num prev = f.fz, back = 0;
	for (const ExitOrder& e : out) {
		if (e.order.z < prev) back += prev - e.order.z;
		prev = e.order.z;
	}
	KT1_CHECK(back / depth <= static_cast<Num>(0.045));
	KT1_CHECK(out[0].internal && out[0].order.x == 1024 && out[0].order.z == 1000);
	KT1_CHECK(!out[1].internal && out[1].order.z == 1160);
	// a rear rally still exits by the side point, then goes to the rally behind
	const std::vector<RallyOrder> rear = {Point(Kind::Move, 1000, 800)};
	f.rally = rear;
	GroundExit(f, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK(out[0].internal && (out[0].order.x == 1024 || out[0].order.x == 976) && out[1].order.z == 800);
}

KT1_CASE("RALLY-CORE-STEPS", "ord_rally.lua: only the engine's moves within 256 elmos leave the exit to the rule; R3d side point of air") {
	const std::vector<QueuedView> near = {{true, true, 1100, 1100}};
	const std::vector<QueuedView> farq = {{true, true, 1300, 1000}};   // 300 > 256
	const std::vector<QueuedView> other = {{false, true, 1000, 1000}};
	KT1_CHECK(EngineStepsOnly(near, 1000, 1000) && !EngineStepsOnly(farq, 1000, 1000) && !EngineStepsOnly(other, 1000, 1000));
	KT1_CHECK(EngineStepsOnly(std::vector<QueuedView>{}, 1000, 1000));
	// AIR-A points (0, 3), (-3, 0), south facing at (1000, 1000): (1000, 1024) and (976, 1000); a rally at (1000, 2000) takes the first
	const std::vector<ExitPoint> air = {{0, 3}, {-3, 0}};
	Num x = 0, z = 0;
	KT1_CHECK(SidePoint(1000, 1000, 0, air, Point(Kind::Move, 1000, 2000), x, z) && x == 1000 && z == 1024);
	RallyOrder g;
	g.kind = Kind::Guard;
	g.point = false;
	KT1_CHECK(!SidePoint(1000, 1000, 0, air, g, x, z));
}

KT1_CASE("RALLY-CORE-REBUILD", "ord_rally.lua Rebuild: drop the engine's steps between the first order and the rally tail") {
	// queue: move (1010, 1050) tag 1 (first, kept), move (1100, 1000) tag 2 (engine step, dropped), rally move cmd 10 tag 3
	const std::vector<QueueEntry> q = {{10, true, false, true, 1010, 1050, 1}, {10, true, false, true, 1100, 1000, 2}, {10, true, false, true, 3000, 3000, 3}};
	const std::vector<int32_t> cmds = {10};
	std::vector<int32_t> drop;
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, false, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>{2});
	// an aircraft: no first order kept, its launch within 160 kept (tag 2 at 100 off), tag 1 at 50 off kept too
	KT1_CHECK(RebuildDrops(q, cmds, 1, true, false, false, 0, 1000, 1000, drop) && drop.empty());
	// R3d's side point is set: the first order goes unless it is the side move by tag
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, true, true, 2, 1000, 1000, drop) && drop == std::vector<int32_t>{1});
	const std::vector<int32_t> fight = {16};
	KT1_CHECK(!RebuildDrops(q, fight, 1, false, false, false, 0, 1000, 1000, drop));   // the tail is not the rally any more
	KT1_CHECK(!RebuildDrops(q, cmds, 4, false, false, false, 0, 1000, 1000, drop));
}

KT1_CASE("RALLY-FAR-SPOT", "the engine's empty spot is dropped where a big product's lies farther out than 256; an order given elsewhere stays") {
	const std::vector<QueueEntry> q = {{10, true, false, true, 1003, 1098, 1}, {10, true, false, true, 1000, 1400, 2}, {10, true, false, true, 3000, 3000, 3}};
	const std::vector<int32_t> cmds = {10};
	std::vector<int32_t> drop;
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, true, false, 0, 1000, 1000, drop, 400) && drop == std::vector<int32_t>({1, 2}));
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, true, false, 0, 1000, 1000, drop, 380) && drop == std::vector<int32_t>{1});
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, true, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>{1});
}

KT1_CASE("RALLY-OWN-POINT", "RR-254: with no rally set, aircraft and ships go to the factory's own point, not to an empty spot") {
	const RallyOrder air = OwnRally(1000, 1000, 0, false), east = OwnRally(1000, 1000, 1, false), ship = OwnRally(1000, 1000, 2, true);
	KT1_CHECK(air.kind == Kind::Move && air.point && air.x == 1000 && air.z == 1040);   // 5 map units ahead
	KT1_CHECK(east.x == 1040 && east.z == 1000);
	KT1_CHECK(ship.x == 1000 && ship.z == 920);                                         // a shipyard: 10
	// an aircraft's queue: the launch leg (tag 1), the empty spot (tag 2), the own point (tag 3): straight to the point
	const std::vector<QueueEntry> q = {{10, true, false, true, 1000, 1096, 1}, {10, true, false, true, 1136, 1042, 2}, {10, true, false, true, 1000, 1040, 3}};
	const std::vector<int32_t> cmds = {10};
	std::vector<int32_t> drop;
	KT1_CHECK(!KeepsLaunch(true, true) && KeepsLaunch(true, false) && !KeepsLaunch(false, false));
	KT1_CHECK(RebuildDrops(q, cmds, 1, KeepsLaunch(true, true), true, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>({1, 2}));
	// a ship: its side point (tag 1), then the own point
	KT1_CHECK(RebuildDrops(q, cmds, 1, false, true, true, 1, 1000, 1000, drop) && drop == std::vector<int32_t>{2});
}

KT1_CASE("RALLY-DS244-PATROL-STEPS", "DS-000244: the engine's free-spot steps leave the queue under a Patrol rally too") {
	const auto step = [](Num x, int32_t tag) { return QueueEntry{10, true, false, true, x, 1000, tag}; };
	const auto patrol = [](Num x, int32_t tag) { return QueueEntry{15, false, false, true, x, 1000, tag}; };
	std::vector<int32_t> drop;
	// an aircraft: launch, two free-spot steps, Move A, the loop's start at A, Patrol B, C
	const std::vector<QueueEntry> move = {step(1100, 1), step(1200, 2), step(1250, 3), step(3000, 4), patrol(3000, 5), patrol(4000, 6), patrol(5000, 7)};
	const std::vector<int32_t> moveCmds = {10, 15, 15};
	KT1_CHECK(RebuildDrops(move, moveCmds, 3, true, false, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>({2, 3}));
	// a ship: only the side point (tag 1) stays in front of the rally
	KT1_CHECK(RebuildDrops(move, moveCmds, 3, false, true, true, 1, 1000, 1000, drop) && drop == std::vector<int32_t>({2, 3}));
	// the rally begins with Patrol: the start stands in front of it
	const std::vector<QueueEntry> first = {step(1200, 1), patrol(1000, 2), patrol(4000, 3)};
	const std::vector<int32_t> firstCmds = {15};
	KT1_CHECK(RebuildDrops(first, firstCmds, 1, true, false, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>{1});
	// a second loop behind a move has its own start
	const std::vector<QueueEntry> two = {step(1200, 1), patrol(1000, 2), patrol(4000, 3), step(5000, 4), patrol(5000, 5), patrol(6000, 6)};
	const std::vector<int32_t> twoCmds = {15, 10, 15};
	KT1_CHECK(RebuildDrops(two, twoCmds, 3, true, false, false, 0, 1000, 1000, drop) && drop == std::vector<int32_t>{1});
	// without its start the tail is not the rally
	const std::vector<QueueEntry> none = {step(1200, 1), patrol(4000, 3)};
	KT1_CHECK(!RebuildDrops(none, firstCmds, 1, true, false, false, 0, 1000, 1000, drop) && drop.empty());
}

KT1_CASE("RALLY-CORE-FACEXIT", "fac_exit.lua on the FAC-002 v5 fixture (cases A, C to F) and the move-off delay") {
	KT1_CHECK_EQ(PassLimit(static_cast<Num>(2.5), 2), static_cast<Num>(4.5));
	const std::vector<WorldPoint> slip = {{1000, 1200}, {1000, 800}};
	KT1_CHECK(NearestExit(slip, 1000, 3000) == 0 && NearestExit(slip, 1000, -500) == 1);
	KT1_CHECK(NearestExit(std::vector<WorldPoint>{}, 0, 0) == -1);
	// 0.6 * max(2, 3) = 1.8: 1.7 not free, 1.9 free; destroyed: free
	KT1_CHECK(!PadFree(static_cast<Num>(1.7), 2, 3, static_cast<Num>(0.6), false) && PadFree(static_cast<Num>(1.9), 2, 3, static_cast<Num>(0.6), false));
	KT1_CHECK(PadFree(0, 2, 3, static_cast<Num>(0.6), true));
	KT1_CHECK_EQ(ShipExitOffset(10, static_cast<Num>(0.2), 5), static_cast<Num>(20));   // 10 * (1 + 0.2 * 5)
	KT1_CHECK(MoveOffDelayFrames(static_cast<Num>(0.2), 30) == 6 && MoveOffDelayFrames(static_cast<Num>(0.2), 10) == 2);
	Num x = 0, z = 0;
	Forward(1, x, z);
	KT1_CHECK(x == 1 && z == 0);
	Forward(9, x, z);
	KT1_CHECK(x == 0 && z == 1);
	std::vector<ExitPoint> m;
	MirroredPoints(3, 1, m);
	KT1_CHECK(m.size() == 2 && m[1].side == -3 && m[1].fwd == 1);
}

KT1_CASE("FACG-CORE-ALLOW", "fac_guard.lua AllowCommand: R9 a script's factory guard is refused; R10 a player's starts an assist") {
	GuardFacts f;
	f.guard = true;
	f.orderedFactory = true;
	f.hasTarget = true;
	f.targetFactory = true;
	KT1_CHECK(AllowGuard(f) == GuardAllow::Assist);
	f.fromLua = true;
	KT1_CHECK(AllowGuard(f) == GuardAllow::Refuse);
	f.fromLua = false;
	f.targetSelf = true;
	KT1_CHECK(AllowGuard(f) == GuardAllow::Pass);
	f.targetSelf = false;
	f.orderedFactory = false;   // a builder may guard a factory
	KT1_CHECK(AllowGuard(f) == GuardAllow::Pass);
	f.orderedFactory = true;
	f.targetFactory = false;
	KT1_CHECK(AllowGuard(f) == GuardAllow::Pass);
	f.targetFactory = true;
	f.guard = false;
	KT1_CHECK(AllowGuard(f) == GuardAllow::Pass);
}

KT1_CASE("FACG-CORE-WAITING", "fac_guard.lua Waiting and START_F: build entries without the one in progress; 0.5 s rounded") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const std::vector<int32_t> q = {-5, -5, -6, 25};
	std::vector<int32_t> w;
	Waiting(q, true, w);
	KT1_CHECK((w == std::vector<int32_t>{-5, -6}));
	Waiting(q, false, w);
	KT1_CHECK((w == std::vector<int32_t>{-5, -5, -6}));
	KT1_CHECK(StartFrames(static_cast<Num>(0.5), 30) == 15 && StartFrames(static_cast<Num>(0.5), 10) == 5 && LookFrames() == 3);
}

KT1_CASE("FACG-CORE-STEP", "fac_guard.lua GameFrame: release, ask the removal, take the item once B lost one, give up after 90 frames") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	AssistRecord r;
	r.of = 2;
	r.at = 100;
	AssistFacts f;
	f.ownGuard = false;
	KT1_CHECK(AssistStep(r, f, 101, 15) == AssistAct::None);      // f <= at + 2: the guard may not be in A's queue yet
	KT1_CHECK(AssistStep(r, f, 103, 15) == AssistAct::Release);
	f.ownGuard = true;
	f.targetBuilding = true;
	f.firstWaiting = -5;
	f.targetQueue = 8;
	KT1_CHECK(AssistStep(r, f, 112, 15) == AssistAct::None);      // before at + START_F
	KT1_CHECK(AssistStep(r, f, 115, 15) == AssistAct::AskRemove && r.waiting && r.n0 == 8 && r.def == -5 && r.waitAt == 115);
	KT1_CHECK(AssistStep(r, f, 118, 15) == AssistAct::None);
	f.targetQueue = 7;
	KT1_CHECK(AssistStep(r, f, 121, 15) == AssistAct::GiveAssistant && !r.waiting);
	f.targetQueue = 8;
	KT1_CHECK(AssistStep(r, f, 124, 15) == AssistAct::AskRemove);
	KT1_CHECK(AssistStep(r, f, 213, 15) == AssistAct::None);      // 124 + 90 = 214
	KT1_CHECK(AssistStep(r, f, 214, 15) == AssistAct::WaitExpired && !r.waiting);
	f.assistantBuilding = true;
	KT1_CHECK(AssistStep(r, f, 217, 15) == AssistAct::None);
	f.alive = false;
	KT1_CHECK(AssistStep(r, f, 220, 15) == AssistAct::Release);
}

KT1_RATE_CASE("FACG-RATE", "RR-27: a removal that never shows is given up after three seconds, looked for ten times a second") {
	const int sps = testCase.StepsPerSecond();
	KT1_CHECK_EQ(LookFrames() * 10, sps);
	AssistRecord r;
	r.waiting = true;
	r.waitAt = 0;
	r.n0 = 1;
	AssistFacts f;
	f.ownGuard = true;
	f.targetQueue = 1;
	KT1_CHECK(AssistStep(r, f, 3 * sps - 1, 0) == AssistAct::None);
	KT1_CHECK(AssistStep(r, f, 3 * sps, 0) == AssistAct::WaitExpired);
}
