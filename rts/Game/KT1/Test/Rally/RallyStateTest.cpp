/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core cases of the rules Rally, Pickup and CargoDeath (LUA-FREE S13, S15): by hand from the Lua.

#include <cmath>

#include "Game/KT1/Core/CargoDeath/CargoDeathState.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Pickup/PickupState.h"
#include "Game/KT1/Core/Rally/FactoryGuard.h"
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

KT1_CASE("FACG-ASSIST-CYCLE", "a factory cannot assist itself or create a guard loop, and old loops terminate") {
	KT1::Core::Rally::State s;
	s.assist[2].of = 3;
	s.assist[3].of = 4;
	KT1_CHECK(s.CanAssist(1, 2));
	KT1_CHECK(!s.CanAssist(4, 2) && !s.CanAssist(3, 2) && !s.CanAssist(1, 1));
	s.assist[4].of = 2;
	KT1_CHECK(!s.CanAssist(1, 2) && s.CanAssist(1, 5));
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

KT1_CASE("RALLYSTATE-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	KT1::Core::Rally::State s;
	s.points[1] = {{1, 2}};
	s.pointsSet[2] = {{3, 4}};
	s.rally[3].push_back({});
	s.held[4] = {5, 6};
	s.leaving[7].sideTag = 8;
	s.assist[9].of = 10;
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
	s.guards[10] = {30, {11}};
	KT1_CHECK(KT1::Core::Formations::SAVE_VERSION == 5u);
	Writer w;
	WalkOut out(w);
	out(s);
	Reader rd(w.Bytes());
	KT1::Core::Formations::State t;
	WalkIn in(rd);
	in(t);
	KT1_CHECK(in.Ok() && rd.AtEnd() && t.groups[a].leader == 7 && t.groups[a].layer == Layer::Ground && t.groups[b].leader == 9 && t.groups[b].layer == Layer::Air);
	KT1_CHECK(Same(s));
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.size() == 1 && s.groups.count(a) == 1);
	s.held.clear();
	s.DropEmptyGroups();
	KT1_CHECK(s.groups.empty() && s.NewGroup(0, 0) == b + 1);   // a number is never used again
}
