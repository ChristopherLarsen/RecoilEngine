/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rules Rally, Pickup and CargoDeath (LUA-FREE S13, S15): by hand from the Lua.

#include <cmath>

#include "Game/KT1/Core/CargoDeath/CargoDeathState.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Pickup/PickupState.h"
#include "Game/KT1/Core/Rally/FactoryGuard.h"
#include "Game/KT1/Core/Rally/RallyCore.h"
#include "Game/KT1/Core/Rally/RallyState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::WalkIn;
using KT1::Core::Registry::WalkOut;
using KT1::Core::Registry::Writer;

template<class S> bool Same(S& s) {
	Writer w;
	WalkOut a(w);
	a(s);
	Reader rd(w.Bytes());
	S t;
	WalkIn in(rd);
	in(t);
	Writer again;
	WalkOut b(again);
	b(t);
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	S u;
	WalkIn broken(cut);
	broken(u);
	return in.Ok() && rd.AtEnd() && again.Bytes() == w.Bytes() && !broken.Ok();
}
}

KT1_CASE("RALLY-MOBILE-KINDS", "a mobile factory's rally is a move, a patrol or a guard, never an attack-move (ZXA0002_unit.bp:3, 48-55; SimCallbacks.lua:288-290)") {
	using KT1::Core::Rally::Kind;
	using KT1::Core::Rally::MobileRally;
	using KT1::Core::Rally::RallyTakes;
	KT1_CHECK(MobileRally(false, 3) == Kind::Move && MobileRally(true, 3) == Kind::Patrol);
	KT1_CHECK(MobileRally(false, 1) == Kind::Guard && MobileRally(true, 1) == Kind::Other);   // nobody patrols to a unit
	KT1_CHECK(MobileRally(false, 0) == Kind::Other && MobileRally(true, 0) == Kind::Other);
	KT1_CHECK(RallyTakes(true, Kind::Move) && RallyTakes(true, Kind::Patrol) && !RallyTakes(true, Kind::Fight) && !RallyTakes(true, Kind::Other));
	KT1_CHECK(RallyTakes(false, Kind::Fight));                                                // a standing factory's stays as it was
}

KT1_CASE("FACG-ASSIST-CYCLE", "a factory cannot assist itself or create a guard loop, and old loops terminate") {
	KT1::Core::Rally::State s;
	s.assist[2].of = 3;
	s.assist[3].of = 4;
	KT1_CHECK(s.CanAssist(1, 2));
	KT1_CHECK(!s.CanAssist(4, 2) && !s.CanAssist(3, 2) && !s.CanAssist(1, 1));
	s.assist[4].of = 2;
	KT1_CHECK(!s.CanAssist(1, 2) && s.CanAssist(1, 5));
}

// PARITY:faf-re CUnitGuardTask.cpp:742-782
KT1_CASE("FACG-OR2C-CHAIN", "a helper is served by the first factory up its chain with an item to spare") {
	KT1::Core::Rally::State s;
	s.assist[3].of = 2;
	s.assist[2].of = 1;
	std::map<int32_t, bool> has;
	const auto spare = [&has](int32_t f) { return has[f]; };
	KT1_CHECK_EQ(s.AssistSource(3, 2, spare), -1);
	has[1] = true;
	KT1_CHECK_EQ(s.AssistSource(3, 2, spare), 1);       // 2 makes the one unit it was given
	KT1_CHECK_EQ(s.AssistSource(2, 1, spare), 1);
	has[2] = true;
	KT1_CHECK_EQ(s.AssistSource(3, 2, spare), 2);
	s.assist[1].of = 3;                                 // a loop serves nobody
	KT1_CHECK_EQ(s.AssistSource(3, 2, spare), -1);
}

KT1_CASE("FACG-OR2C-SPARE", "what a factory can spare: its waiting items; the running one only from its own one-item loop") {
	using namespace KT1::Core::Rally;
	const int32_t two[] = {-3, 0, -4}, one[] = {-3};
	KT1_CHECK(SpareOf(two, true, true, false).cmds == std::vector<int32_t>{-4} && !SpareOf(two, true, true, false).copyRunning);
	KT1_CHECK(SpareOf(one, true, false, false).cmds.empty());
	KT1_CHECK(SpareOf(one, true, true, false).cmds == std::vector<int32_t>{-3} && SpareOf(one, true, true, false).copyRunning);
	KT1_CHECK(SpareOf(one, true, true, true).cmds.empty());                    // a helper's given job is no loop
	KT1_CHECK(SpareOf(one, false, true, false).cmds == std::vector<int32_t>{-3} && !SpareOf(one, false, true, false).copyRunning);
	KT1_CHECK(SpareOf({}, true, true, false).cmds.empty() && !SpareOf({}, true, true, false).copyRunning);
}

KT1_CASE("FACG-DS133-PRODUCT-NO-ASSIST-GUARD", "DS-000133: a finished unit does not inherit its factory's assist order") {
	using KT1::Core::Rally::ProductInherits;
	KT1_CHECK(!ProductInherits(true, 7, 7));    // the guard on the assisted factory
	KT1_CHECK(ProductInherits(true, 8, 7));     // a guard on another unit is a rally order
	KT1_CHECK(ProductInherits(true, 7, -1));    // a script's guard: no assist
	KT1_CHECK(ProductInherits(false, 7, 7));
	KT1_CHECK(ProductInherits(false, -1, -1));
}

KT1_CASE("FACG-DS96-UPGRADE-KEEPS-ASSIST", "DS-000096: a factory's upgrade keeps the assists on it and its own") {
	KT1::Core::Rally::State s;
	s.assist[1].of = 7;            // helpers 1 and 2 assist 7, which assists 9; 3 assists another
	s.assist[1].at = 40;
	s.assist[2].of = 7;
	s.assist[2].waiting = true;
	s.assist[7].of = 9;
	s.assist[3].of = 8;
	const auto carry = s.CarryAssist(7);
	s.assist.erase(7);             // the old unit's death, as Rally::Destroyed
	s.TargetGone(7, [](int32_t) {});
	KT1_CHECK_EQ(s.assist.size(), static_cast<size_t>(1));
	s.RestoreAssist(carry, 20);
	KT1_CHECK_EQ(s.assist.size(), static_cast<size_t>(4));
	KT1_CHECK(s.assist[1].of == 20 && s.assist[1].at == 40);
	KT1_CHECK(s.assist[2].of == 20 && !s.assist[2].waiting);
	KT1_CHECK(s.assist[20].of == 9 && s.assist[3].of == 8);
	KT1_CHECK_EQ(s.AssistRoot(1, 20), 9);
	KT1::Core::Rally::State none;
	none.RestoreAssist(none.CarryAssist(7), 20);
	KT1_CHECK(none.assist.empty());
}

KT1_CASE("FACG-RALLY-ROOT", "03-031: long factory chains use the final rally and a cycle falls back to the origin") {
	KT1::Core::Rally::State s;
	for (int i = 0; i < 12; ++i) s.assist[i].of = i + 1;
	KT1_CHECK_EQ(s.AssistRoot(0, 1), 12);
	KT1_CHECK_EQ(s.AssistRoot(12, -1), -1);
	s.assist[12].of = 4;
	KT1_CHECK_EQ(s.AssistRoot(0, 1), -1);
}

KT1_CASE("FACG-ASSIST-COMPATIBLE", "a factory takes the first waiting job it can build, skipping the running item") {
	using namespace KT1::Core::Rally;
	const int32_t orders[] = {-3, 0, -4, -5};
	std::vector<int32_t> waiting;
	Waiting(orders, true, waiting);
	const std::map<int32_t, int32_t> options{{-3, 0}, {-5, 0}};
	KT1_CHECK(FirstBuildable(waiting, options) == -5);
	waiting.pop_back();
	KT1_CHECK(FirstBuildable(waiting, options) == 0);
	KT1_CHECK(FirstBuildable(orders, options) == -3);
}

KT1_CASE("FACG-ASSIST-TAG", "sharing a repeated build type takes its earliest waiting copy and preserves queue order") {
	using namespace KT1::Core::Rally;
	struct Order {
		int32_t cmd, tag;
		int32_t GetID() const { return cmd; }
		int32_t GetTag() const { return tag; }
	};
	const Order queue[] = {{0, 0}, {-3, 10}, {-3, 11}, {-5, 12}, {-3, 13}};
	KT1_CHECK(WaitingTag(queue, true, -3) == 11);
	KT1_CHECK(WaitingTag(queue, false, -3) == 10);
	KT1_CHECK(WaitingTag(queue, true, -5) == 12);
	KT1_CHECK(WaitingTag(queue, true, -6) == 0);
}

KT1_CASE("RALLY-STOP-EXIT", "11-089: stopping a released unit drops its drive and preserves the factory's next rally") {
	using namespace KT1::Core::Rally;
	State s;
	s.rally[1] = {KeptOrder{10, -1, true, 8, 0, 64}};
	s.driven[2] = s.driven[3] = DrivePlan{};
	s.drivenRally[2] = s.drivenRally[3] = 1;
	s.leaving[4].fac = 1;
	s.launches[4] = {1, 7, true};
	KT1_CHECK(s.StopExit(2));
	KT1_CHECK(!s.StopExit(2) && !s.drivenRally.contains(2));
	KT1_CHECK(s.driven.contains(3) && s.drivenRally.contains(3));
	KT1_CHECK(!s.StopExit(4) && s.leaving.empty() && s.launches.empty());
	KT1_CHECK(s.rally.at(1).size() == 1);
}

KT1_CASE("RALLY-TARGET-GONE", "losing a ferry marker removes only its target orders and restores a now-empty default rally") {
	using namespace KT1::Core::Rally;
	State s;
	const KeptOrder marker{25, 8, false}, move{10, -1, true, 8, 0, 64}, guard{25, 7, false};
	s.rally[1] = {marker, move, marker, guard};
	s.rally[2] = {marker};
	s.rally[3] = {guard};
	s.scriptRally[1] = s.scriptRally[2] = true;
	s.assist[4].of = 8;
	s.assist[5].of = 3;
	s.leaving[6].fac = 8;
	s.drivenRally[9] = 8;
	s.launches[10] = {8, 1, true};
	s.launches[11] = {3, 2, false};
	std::vector<int32_t> published;
	s.TargetGone(8, [&](int32_t factory) { published.push_back(factory); });
	KT1_CHECK(published == std::vector<int32_t>({1, 2}));
	KT1_CHECK(s.rally[1].size() == 2 && s.rally[1][0].x == 8 && s.rally[1][1].target == 7);
	KT1_CHECK(s.rally[3].size() == 1 && !s.rally.contains(2) && !s.scriptRally.contains(2) && s.scriptRally[1]);
	KT1_CHECK(!s.assist.contains(4) && s.assist.contains(5) && s.leaving.empty() && s.drivenRally.empty());
	KT1_CHECK(!s.launches.contains(10) && s.launches.contains(11));
}

KT1_CASE("RALLY-TARGET-UPGRADED", "a rally that names a building goes on to its upgrade, in the same place of the same rally") {
	using namespace KT1::Core::Rally;
	State s;
	const KeptOrder mine{25, 8, false}, move{10, -1, true, 8, 0, 64}, other{25, 7, false};
	s.rally[1] = {mine, move, other};
	s.rally[2] = {mine};
	s.rally[3] = {other};
	s.rally[8] = {mine};
	s.scriptRally[1] = true;
	const auto carry = s.CarryTargets(8);
	s.rally.erase(8);                                     // what the old building's death does
	s.TargetGone(8, [](int32_t) {});
	std::vector<int32_t> published;
	s.RestoreTargets(carry, 8, 18, [&](int32_t factory) { published.push_back(factory); });
	KT1_CHECK(published == std::vector<int32_t>({1, 2}));
	KT1_CHECK(s.rally[1].size() == 3 && s.rally[1][0].target == 18 && s.rally[1][1].x == 8 && s.rally[1][2].target == 7);
	KT1_CHECK(s.rally[2].size() == 1 && s.rally[2][0].target == 18 && s.rally[3][0].target == 7 && !s.rally.contains(8));
	KT1_CHECK(s.scriptRally.at(1) && !s.scriptRally.contains(2));
}

KT1_CASE("RALLY-PRESERVE-ORDERS", "launch cleanup requires an intact rally and leaves unrelated tasks alone") {
	using namespace KT1::Core::Rally;
	const QueueEntry step{10, true, false, true, 100, 100, 1};
	const QueueEntry guard{25, false, false, false, 0, 0, 2};
	const QueueEntry goal{10, true, false, true, 1200, 1200, 3};
	const std::vector<int32_t> rally{10};
	std::vector<int32_t> drop;
	const auto clean = [&](const std::vector<QueueEntry>& queue, int n) {
		return RebuildDrops(queue, rally, n, false, true, false, 0, 100, 100, drop);
	};
	KT1_CHECK(clean({step, goal}, 1) && drop == std::vector<int32_t>{1});
	KT1_CHECK(!clean({step, guard, goal}, 1) && drop.empty());
	KT1_CHECK(!clean({step, guard}, 1) && drop.empty());
	KT1_CHECK(!clean({step}, 0) && drop.empty());
}

KT1_CASE("RALLYSTATE-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	KT1::Core::Rally::State s;
	s.points[1] = {{1, 2}};
	s.pointsSet[2] = {{3, 4}};
	s.rally[3].push_back({});
	s.held[4] = {5, 6};
	s.leaving[7].sideTag = 8;
	s.assist[9].of = 10;
	s.launches[11] = {12, 13, true};
	KT1_CHECK(Same(s) && s.PointsOf(1)->size() == 1 && s.PointsOf(2)->front().side == 3 && s.PointsOf(3) == nullptr);
}

KT1_CASE("PICKUP-POINT", "ORD-013 D1: one unit past the walking distance stays, within it walks to the transport; several walk to their centre") {
	using namespace KT1::Core::Pickup;
	const Plan far = PointFor(0, 0, {{30, 40}}, 49);
	KT1_CHECK(far.way == STAY && far.x == 30 && far.z == 40);
	const Plan near = PointFor(1, 2, {{31, 42}}, 50);
	KT1_CHECK(near.way == WALK && near.x == 1 && near.z == 2);
	const Plan two = PointFor(0, 0, {{100, 0}, {200, 50}}, 10);
	KT1_CHECK(two.way == WALK && two.x == 150 && two.z == 25);
	State s;
	s.kinds[1] = {2, 3};
	s.jobs[4].seq.push_back({});
	s.jobOf[5] = 4;
	KT1_CHECK(Same(s) && s.jobs[4].Of(0) != nullptr && s.jobs[4].Of(1) == nullptr);
}

KT1_CASE("CARGODEATH-CUT", "ORD-014 R7, R8: an offset is cut to the spread of the places; one unit alone lies at the centre") {
	using namespace KT1::Core::CargoDeath;
	std::vector<std::pair<float, float>> one = {{30, 40}}, two = {{30, 40}, {30, 30}};
	Cut(one);
	KT1_CHECK(one[0].first == 0.0f && one[0].second == 0.0f);
	Cut(two);
	KT1_CHECK(std::fabs(std::sqrt(two[0].first * two[0].first + two[0].second * two[0].second) - 10.0f) < 1e-4f);
	State s;
	s.inside = {1};
	s.fate[2] = {LANDED, 3, 4, 5};
	s.deferred[6] = {7, {{8, 9, 10}}};
	s.orphans = {11};
	KT1_CHECK(Same(s));
}

KT1_CASE("PICKUP-SAVE", "the loads and why a cargo left its load come back from a save") {
	KT1::Core::Pickup::State s;
	s.jobs[3].seq.push_back({});
	s.jobOf[4] = 3;
	s.dropped[5] = "stranded";
	auto& waits = s.ferryRiders[6];
	waits.factory = 9;
	waits.called = waits.hasGoal = true;
	waits.gx = 70;
	waits.rest = {{15, -1, true, 1, 2, 3}, {25, 12, false}};
	waits.added = {{16, 32, {7, 0, 8}}, {25, 32, {12}}};
	KT1_CHECK(Same(s));
}

KT1_CASE("FORMSTATE-SAVE", "held slots, groups, batches and guards come back; a group no held unit is of goes") {
	using Layer = KT1::Core::Formations::Layer;
	KT1::Core::Formations::State s;
	const int32_t a = s.NewGroup(1, 0), b = s.NewGroup(0, 1);
	s.groups[a].ids = {7, 8};
	s.groups[b].ids = {9};
	s.groups[a].leader = 7;                                // FRM-002 v2: non-default leader/layer, through the save
	s.groups[b].leader = 9;
	s.groups[b].layer = Layer::Air;
	s.held[8].group = a;
	s.held[9].group = a;                                   // moved on to the first group
	s.batches.push_back({1, true, {1, 2, 3}, {7, 8}});
	s.batches[0].after.push_back({8, 16, 32, 2, 5, 6, {70, 0, 80}});   // an attack-move queued behind it, with its mark
	s.guards[10] = {30, {11}};
	s.leads[a].form = s.leads[a].arrived = true;           // FRM-006: the leader record and a follower's place
	s.leads[a].priority = {{7, 4}, {8, 2}};
	s.leads[a].counted = {8};
	s.follow[8].MovePlace({5, 6});
	s.follow[8].ownUntil = 900;
	KT1_CHECK(KT1::Core::Formations::SAVE_VERSION == 13u && KT1::Core::Formations::SAVE_VERSION_NO_LAID == 12u && KT1::Core::Formations::SAVE_VERSION_NO_LATER == 11u && KT1::Core::Formations::SAVE_VERSION_NO_REACH == 10u && KT1::Core::Formations::SAVE_VERSION_NO_FORMS == 9u
	       && KT1::Core::Formations::SAVE_VERSION_NO_ROWS == 8u
	       && KT1::Core::Formations::SAVE_VERSION_NO_AIM == 7u
	       && KT1::Core::Formations::SAVE_VERSION_NO_LEAD == 6u
	       && KT1::Core::Formations::SAVE_VERSION_NO_NEXT == 5u);
	s.batches[0].laid = true;                              // its start is under way
	s.batches[0].plan.push_back({{KT1::Core::Formations::Category::Front, 8, 1, 2, 3, 4, true, 5, 6}, a, 9, 10, true});
	s.batches[0].facts = {1, 2, 3, 0, -1, 7, 8, 40, 11, 12};
	Writer w;
	WalkOut out(w);
	out(s);
	Reader rd(w.Bytes());
	KT1::Core::Formations::State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd() && t.groups[a].leader == 7 && t.groups[a].layer == Layer::Ground && t.groups[b].leader == 9 && t.groups[b].layer == Layer::Air);
	KT1_CHECK(t.leads[a].form && t.leads[a].arrived && t.leads[a].priority[7] == 4 && t.leads[a].Counted(8) && t.follow[8].x == 5 && t.follow[8].ownUntil == 900);
	KT1_CHECK(t.batches[0].after.size() == 1 && t.batches[0].after[0].player == 2 && t.batches[0].after[0].issueHigh == 6 && t.batches[0].after[0].params[2] == 80);
	KT1_CHECK(t.batches[0].laid && t.batches[0].plan.size() == 1 && t.batches[0].plan[0].slot == s.batches[0].plan[0].slot && t.batches[0].plan[0].group == a
	       && t.batches[0].plan[0].z == 10 && t.batches[0].plan[0].fallback && t.batches[0].facts.count == 40 && t.batches[0].facts.issueHigh == 12);
	Writer old;                                            // a version 6 save: no leaders, so its moves go on without
	WalkOut before(old);
	s.WalkNoLead(before);
	Reader oldBytes(old.Bytes());
	KT1::Core::Formations::State v6;
	WalkIn oldIn(oldBytes);
	v6.WalkNoLead(oldIn);
	KT1_CHECK(oldIn.Ok() && oldBytes.AtEnd() && v6.held[8].group == a && v6.leads.empty() && v6.follow.empty() && v6.FormOf(a) == nullptr);
	KT1_CHECK(Same(s));
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.size() == 1 && s.groups.count(a) == 1);
	s.batches.clear();                                     // no start under way needs the group either
	s.held.clear();
	s.DropEmptyGroups();
	KT1_CHECK(s.leads.empty());                            // and its leader record with it
	KT1_CHECK(s.groups.empty() && s.NewGroup(0, 0) == b + 1);   // a number is never used again
}

KT1_CASE("RALLYSTATE-SAVE-V3", "a save from before the launches still reads, with none") {
	KT1::Core::Rally::State s, t;
	s.rally[3].push_back({});
	s.drivenRally[5] = 3;
	Writer w;
	WalkOut a(w);
	s.WalkV3(a);
	Reader rd(w.Bytes());
	WalkIn in(rd);
	t.WalkV3(in);
	KT1_CHECK(in.Ok() && rd.AtEnd() && t.rally.contains(3) && t.drivenRally[5] == 3 && t.launches.empty());
}
