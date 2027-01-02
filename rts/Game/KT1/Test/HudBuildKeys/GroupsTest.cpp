/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudBuildKeys Groups (hud_buildkeys.lua).

#include "../KT1Test.h"

#include "Game/KT1/Core/HudBuildKeys/Groups.h"
#include "Game/KT1/Test/TestIdent.h"

#include <utility>

using namespace KT1::Core::HudBuildKeys;
using KT1::Test::Is;
using KT1::Test::Race;

namespace {
Table Sample() {
	Table t;
	t.groups = {{"power", "Power", {"PGEN", "HYDRO"}, {"ENG"}}, {"aa", "Anti-air", {"AA"}, {"AA"}}};
	t.wired = {{"a_pgen", {"power", "builder", 2}}, {"a_cmd", {"command", "start", 1}}};
	return t;
}
}

KT1_CASE("HUD-BUILDKEYS-PLACE", "the roster row decides, else the unit's role and the path") {
	const auto t = Sample();
	const auto& g = t.groups[0];
	const auto w = t.Place(g, true, 5, {"a_pgen", "Generator", Is("T2-BLD-PGEN"), true});
	KT1_CHECK(w && w->tier == 0 && w->rank == 2 && !t.Place(g, false, 5, {"a_pgen", "", Is("T2-BLD-PGEN"), true}));
	const auto f = t.Place(g, true, 6, {"fix", "Hydro", Is("T1-BLD-HYDRO", Race::Arachnid), true});
	KT1_CHECK(f && f->tier == 1 && f->rank == 2 && !t.Place(g, false, 6, {"fix", "", Is("T1-BLD-HYDRO", Race::Arachnid), true}));
	KT1_CHECK(t.Place(g, false, 7, {"eng", "Engineer", Is("T1-LAND-ENG"), false})->tier == 1);
	KT1_CHECK(t.GroupOf({"a_pgen", "", {}, true}) == "power" && t.GroupOf({"a_cmd", "", Is("T1-BLD-AA"), true}).empty());
	KT1_CHECK(t.GroupOf({"x", "", Is("T3-BLD-AA", Race::Human, 2), true}) == "aa" && t.GroupOf({"x", "", Is("T3-BLD-PD"), true}).empty());
}
KT1_CASE("HUD-BUILDKEYS-ORDER", "tier, then rank, then the title") {
	std::vector<Item> v = {{1, 2, 1, "a"}, {2, 1, 2, "b"}, {3, 1, 2, "a"}, {4, 1, 1, "z"}};
	Table::Sort(v);
	KT1_CHECK(v[0].id == 4 && v[1].id == 3 && v[2].id == 2 && v[3].id == 1);
}
KT1_CASE("HUD-BUILDKEYS-CYCLE", "advances, wraps, steps back; restarts on another selection or after the reset time") {
	Cycle c;
	const std::vector<Item> items = {{1}, {2}, {3}};
	KT1_CHECK(c.Press("g", {1}, items, false, 0).index == 0 && c.Press("g", {1}, items, false, 1).index == 1);
	KT1_CHECK(c.Press("g", {1}, items, true, 2).index == 0 && c.Press("g", {1}, items, true, 3).index == 2);
	KT1_CHECK(c.Press("g", {1}, items, false, 4).index == 0 && !c.Press("g", {2}, items, false, 4).continued);
	KT1_CHECK(!c.Press("g", {2}, items, false, 5.2f).continued);
}

KT1_CASE("HUD-BUILDKEYS-ONE-PRODUCT", "five quick presses of a group with one product are five units; with two the last press counts") {
	const auto queued = [](const std::vector<Item>& items) {   // as KT1HudBuildKeys.cpp Press and Commit
		Cycle c;
		int pending = 0, sent = 0;
		for (int i = 0; i < 5; ++i) {
			if (!c.Press("g", {1}, items, false, 0.2f * static_cast<float>(i)).continued) sent += std::exchange(pending, 0);
			pending = 1;
			if (QueuesAtOnce(items.size())) sent += std::exchange(pending, 0);
		}
		return sent + pending;
	};
	KT1_CHECK_EQ(queued({{1}}), 5);
	KT1_CHECK_EQ(queued({{1}, {2}}), 1);
}

KT1_CASE("HUD-BUILDKEYS-SETTLE", "settle the previous factory pick on changed options, selection or configured timeout") {
	Cycle c;
	std::vector<Item> items = {{1}, {2}};
	const float delay = ResetSeconds(250);
	KT1_CHECK(!c.Press("g", {1, 2}, items, false, 0, delay).continued);
	KT1_CHECK(c.Press("g", {1, 2}, items, false, 0.25f, delay).continued);
	KT1_CHECK(!c.Press("g", {1, 3}, items, false, 0.3f, delay).continued);
	items[1].id = 3;
	KT1_CHECK(!c.Press("g", {1, 3}, items, false, 0.4f, delay).continued);
	KT1_CHECK(!c.Press("g", {1, 3}, items, false, 0.7f, delay).continued);
	KT1_CHECK(c.Press("g", {1, 3}, items, false, 3.0f, ResetSeconds(3000)).continued);
}
