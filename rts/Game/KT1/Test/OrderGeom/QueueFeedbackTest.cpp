/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom QueueFeedback: the port of hud_queuefeedback.lua's ghosts and append rings (D12).

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/OrderGeom/QueueFeedback.h"

using namespace KT1::Core::OrderGeom;

namespace {
Route R(std::vector<std::array<LuaNumber, 2>> pts) {
	Route r;
	for (const auto& p : pts) r.push_back({p[0], 0.0f, p[1]});
	return r;
}
}

KT1_CASE("QFEED-PREDICT", "11-124 replace, append, superseded clicks, delayed confirmations and rejection") {
	struct Cmd { int id = 0, nParams = 0; float params[3] = {}; };
	PendingOrders<Cmd> pending;
	const Cmd a{10, 3, {1, 0, 2}}, b{10, 3, {3, 0, 4}}, c{25, 1, {8}};
	pending.Give(1, a, false);
	pending.Give(1, b, false);
	pending.Give(1, c, true);
	pending.Give(2, c, true);
	pending.Echo(1, 10, {1, 0, 2});
	std::vector<Cmd> path{a};
	pending.Apply(1, -1, path);
	KT1_CHECK(path.size() == 2 && path[0].params[0] == 3 && path[1].id == 25);
	pending.Echo(1, 10, {3, 99, 4});
	path = {b};
	pending.Apply(1, 1, path);
	KT1_CHECK(path.size() == 1);
	pending.Apply(1, -1, path);
	KT1_CHECK(path.size() == 2 && path.back().id == 25);
	pending.Echo(1, 25, {8});
	pending.Apply(1, -1, path);
	KT1_CHECK(path.size() == 2);
	pending.Give(1, Cmd{}, false);
	pending.Apply(1, -1, path);
	KT1_CHECK(path.empty());
	pending.Forget(1);
	int expired = -1;
	pending.Age(2.0f, [&](int unit) { expired = unit; });
	pending.Apply(2, -1, path);
	KT1_CHECK(expired == 2 && path.empty());
}

KT1_CASE("QFEED-FACTORY-RALLY", "a factory's published rally is its confirmed list: Move A, then Shift Patrol B, C draw A, B, C (L20180)") {
	struct Cmd { int id = 0, nParams = 0; float params[3] = {}; };
	PendingOrders<Cmd> pending;
	const Cmd a{10, 3, {100, 0, 200}}, b{15, 3, {300, 0, 200}}, c{15, 3, {300, 0, 400}};
	pending.Give(7, a, false);
	pending.Give(7, b, true);
	pending.Give(7, c, true);
	std::vector<Cmd> path;                               // nothing published yet: the clicks alone
	pending.Apply(7, -1, path, false);
	KT1_CHECK(path.size() == 3 && path[0].params[0] == 100);
	path = {a, b};                                       // A and B published, C still on its way: no doubles
	pending.Apply(7, -1, path, true);
	KT1_CHECK(path.size() == 3 && path[0].id == 10 && path[1].params[2] == 200 && path[2].params[2] == 400);
	pending.Age(2, [](int) {});                          // the engine refuses rally orders: no echo, the clicks age out
	path = {a, b, c};
	pending.Apply(7, -1, path, true);
	KT1_CHECK(path.size() == 3 && path[0].params[0] == 100);   // A stays first, after release and on re-hold
	const Cmd d{10, 3, {500, 0, 500}};                   // changing the rally: a new plain click replaces it
	pending.Give(7, d, false);
	pending.Apply(7, -1, path, true);
	KT1_CHECK(path.size() == 1 && path[0].params[0] == 500);
}

KT1_CASE("QFEED-REWRITES", "rejected orders age independently, and the sim may rewrite a group's fight per member") {
	struct Cmd { int id = 0, nParams = 0; float params[3] = {}; };
	PendingOrders<Cmd> pending;
	const Cmd target{20, 1, {10}}, fight{16, 3, {10, 0, 40}};
	pending.Give(1, target, false);
	pending.Echo(1, 20, {10, 0, 30}); // ground point with x equal to the unit id
	std::vector<Cmd> path;
	pending.Apply(1, -1, path);
	KT1_CHECK(path.size() == 1 && path[0].id == 20);
	int expired = 0;
	auto redraw = [&](int unit) { expired = unit; };
	pending.Age(1, redraw);
	pending.Give(1, fight, true);
	pending.Give(2, fight, true);
	pending.Age(0.6f, redraw);
	path.clear();
	pending.Apply(1, -1, path);
	KT1_CHECK(expired == 1 && path.size() == 1 && path[0].id == 16);
	pending.Echo(1, 39404, {10, 1, 40});
	pending.Echo(2, 10, {10, 1, 40});
	path.clear();
	pending.Apply(1, -1, path);
	pending.Apply(2, -1, path);
	KT1_CHECK(path.empty());
}

KT1_CASE("QFEED-GOAL-CELL", "11-124 a snapped move confirms only the original click, even in the same cell") {
	struct Cmd { int id = 0, nParams = 0; float params[3] = {}; };
	PendingOrders<Cmd> pending;
	const Cmd a{10, 3, {10, 0, 40}}, b{10, 3, {11, 0, 40}};
	pending.Give(1, a, false);
	pending.Give(1, b, false);
	pending.Echo(1, 10, {12, 4, 44}, std::pair{10.0f, 40.0f});
	std::vector<Cmd> path;
	pending.Apply(1, -1, path);
	KT1_CHECK(path.size() == 1 && path[0].params[0] == 11);
	pending.Echo(1, 10, {12, 4, 44}, std::pair{11.0f, 40.0f});
	path.clear();
	pending.Apply(1, -1, path);
	KT1_CHECK(path.empty());
}

KT1_CASE("QFEED-LOOK", "ghost alpha 0.8 f, sink 4 - 8 (1 - f), ring 7 f + 2; append alpha 1 - f, ring 10 + 22 f") {
	const QueueLook look;
	const GhostFrame g0 = GhostAt(0.0f, look);
	KT1_CHECK(g0.alpha == 0.8f && g0.sink == 4.0f && g0.ringR == 9.0f);
	const GhostFrame g1 = GhostAt(0.3f, look);
	const LuaNumber f = 1 - 0.3f / 0.6f;
	KT1_CHECK(g1.alpha == 0.8f * f && g1.sink == 4 - 8 * (1 - f) && g1.ringR == 7 * f + 2);
	const AppendFrame a = AppendAt(0.4f, look);
	KT1_CHECK(a.alpha == 1 - 0.4f / 0.8f && a.r == 10 + 22 * (0.4f / 0.8f));
}

KT1_CASE("QFEED-EVENTS", "unwatched units and Shift build orders add nothing; a replace adds a ghost of the old route, Shift an append with its place") {
	QueueFeedback q;
	const QPoint p{100.0f, 5.0f, 200.0f};
	KT1_CHECK(!q.Command(7, false, false, true, p, 0, 1.0f));               // not selected
	q.last[7] = R({{0, 0}, {80, 80}, {160, 40}});
	q.last[8] = R({{0, 0}});
	KT1_CHECK(!q.Command(7, true, true, true, p, 2, 1.0f));                 // Shift build order: its site shows
	KT1_CHECK(!q.Command(8, false, false, false, p, 0, 1.0f));              // no route to ghost (only the unit's position)
	KT1_CHECK(q.Command(7, false, false, false, p, 0, 1.0f) && q.ghosts.size() == 1 && q.ghosts[0].pts.size() == 3);
	KT1_CHECK(q.Command(7, true, false, true, p, 2, 1.0f) && q.appends.size() == 1 && q.appends[0].n == 3);
	KT1_CHECK(!q.Command(7, true, false, false, p, 2, 1.0f));               // Shift without a point
	KT1_CHECK(q.replaced == 1 && q.appended == 1);
}

KT1_CASE("QFEED-SAME", "the same route (8-elmo cells) within 0.05 s is one ghost; appends within 16 elmos and 0.05 s are one") {
	QueueFeedback q;
	KT1_CHECK(q.AddGhost(R({{0, 0}, {80, 80}}), 1.0f));
	KT1_CHECK(!q.AddGhost(R({{50, 50}, {81, 87}}), 1.04f));                 // same cell, unit elsewhere
	KT1_CHECK(q.AddGhost(R({{0, 0}, {89, 80}}), 1.04f));                    // another cell
	KT1_CHECK(q.AddGhost(R({{0, 0}, {80, 80}}), 1.06f));                    // later
	KT1_CHECK(q.AddAppend({100, 0, 100}, 2, 1.0f));
	KT1_CHECK(!q.AddAppend({115, 0, 85}, 2, 1.01f));
	KT1_CHECK(q.AddAppend({117, 0, 100}, 2, 1.01f));
	KT1_CHECK(RouteKey(R({{0, 0}, {-1, 15}}), q.look) == (std::vector<std::pair<int, int>>{{-1, 1}}));
}

KT1_CASE("QFEED-VISIT", "drawn newest first while age <= the time; removed after it") {
	QueueFeedback q;
	q.AddGhost(R({{0, 0}, {80, 80}}), 0.0f);
	q.AddGhost(R({{0, 0}, {800, 80}}), 0.5f);
	q.AddAppend({100, 0, 100}, 2, 0.0f);
	std::vector<LuaNumber> seen;
	int apps = 0;
	q.Visit(0.6f, [&](const Ghost& g, const GhostFrame&) { seen.push_back(g.t); }, [&](const Append&, const AppendFrame&) { apps += 1; });
	KT1_CHECK(seen.size() == 2 && seen[0] == 0.5f && seen[1] == 0.0f && apps == 1);
	seen.clear();
	q.Visit(0.61f, [&](const Ghost& g, const GhostFrame&) { seen.push_back(g.t); }, [&](const Append&, const AppendFrame&) { apps += 1; });
	KT1_CHECK(seen.size() == 1 && q.ghosts.size() == 1);
	q.Visit(0.81f, [](const Ghost&, const GhostFrame&) {}, [](const Append&, const AppendFrame&) {});
	KT1_CHECK(q.appends.empty());
}
