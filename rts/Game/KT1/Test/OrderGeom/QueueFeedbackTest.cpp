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
