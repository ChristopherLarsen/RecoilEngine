/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudSelect/Select.h"

using namespace KT1::Core::HudSelect;

KT1_CASE("HUD-SELECT-BAND", "a band replaces; a Shift band adds what is missing, else removes") {
	KT1_CHECK(Band({3, 1}, {7}, false) == Units({3, 1}));
	KT1_CHECK(Band({3, 7}, {7}, true) == Units({7, 3}));
	KT1_CHECK(Band({7}, {7, 8}, true) == Units({8}));
	KT1_CHECK(Band({}, {7}, true) == Units({7}) && Band({}, {7}, false).empty());
}

KT1_CASE("HUD-SELECT-PRIORITY", "a mixed band takes fighters, else builders, else structures") {
	const auto rank = [](int u) { return u / 10; };
	KT1_CHECK(Preferred({21, 1, 11, 2, 22}, rank) == Units({1, 2}));
	KT1_CHECK(Preferred({21, 11, 12}, rank) == Units({11, 12}));
	KT1_CHECK(Preferred({21, 22}, rank) == Units({21, 22}) && Preferred({}, rank).empty());
}

KT1_CASE("HUD-SELECT-CLICK", "plain, Shift, Ctrl, both, and a double click") {
	const auto kind = [](int u) { return u % 2; };
	const Units all{1, 3, 5}, shown{1, 3};
	KT1_CHECK(Click({2}, 1, {}, false, kind, all, shown) == Units({1}));
	KT1_CHECK(Click({2}, 1, {true, false}, false, kind, all, shown) == Units({2, 1}));
	KT1_CHECK(Click({1, 2}, 1, {true, false}, false, kind, all, shown) == Units({2}));
	KT1_CHECK(Click({2}, 1, {false, true}, false, kind, all, shown) == all);
	KT1_CHECK(Click({1, 2, 3}, 1, {true, true}, false, kind, all, shown) == Units({2}));
	KT1_CHECK(Click({2, 3}, 1, {true, true}, false, kind, all, shown) == Units({2, 3, 1, 5}));
	KT1_CHECK(Click({2}, 1, {}, true, kind, all, shown) == shown);
}

KT1_CASE("HUD-SELECT-GROUPS", "membership of several groups, stealing, deaths and joins") {
	Groups g;
	const auto alive = [](int u) { return u != 9; };
	g.Assign(1, {5, 2, 9}, false);
	g.Assign(2, {5}, false);
	KT1_CHECK(g.Members(1, alive) == Units({2, 5}) && g.Of(5) == Units({1, 2}));
	g.Assign(3, {5}, true);
	KT1_CHECK(g.Of(5) == Units({3}) && g.Members(2, alive).empty());
	KT1_CHECK(g.Forget(5) == Units({3}) && g.Of(5).empty());
	g.Join(7, {1, 4});
	KT1_CHECK(g.Of(7) == Units({1, 4}));
	g.Assign(1, {}, false);
	KT1_CHECK(g.Members(1, alive).empty());
}

KT1_CASE("HUD-SELECT-FACTORY", "only own production with inheritance enabled joins all factory groups") {
	Groups groups;
	groups.Assign(0, {1, 2}, false);
	groups.Assign(5, {1}, false);
	groups.Produced(3, 1, true, false);
	groups.Produced(4, 1, false, true);
	groups.Produced(5, 1, true, true);
	groups.Produced(6, 7, true, true);
	KT1_CHECK(groups.Of(3).empty() && groups.Of(4).empty() && groups.Of(6).empty());
	KT1_CHECK(groups.Of(5) == Units({0, 5}) && groups.Of(1) == groups.Of(5));
}

KT1_CASE("HUD-SELECT-RECALL-TAPS", "the configured window is in milliseconds and a jump consumes the pair") {
	RecallTaps taps;
	KT1_CHECK(!taps.Tap(1, 0.0f, 100));
	KT1_CHECK(!taps.Tap(1, 0.25f, 100));
	KT1_CHECK(taps.Tap(1, 0.75f, 500));
	KT1_CHECK(!taps.Tap(1, 0.8f, 1000));
	KT1_CHECK(!taps.Tap(0, 1.0f, 1000));
	KT1_CHECK(taps.Tap(0, 1.75f, 1000));
}

KT1_CASE("HUD-SELECT-FACE", "command unit, experimental, tier, factory") {
	KT1::Core::HudKit::Def c, x, t, f;
	c.params["command_unit"] = "1";
	x.params["eco_code"] = "T4-LAND";
	t.params["tier"] = "3";
	f.factory = true;
	KT1_CHECK(FaceScore(c) > FaceScore(x) && FaceScore(x) > FaceScore(t) && FaceScore(t) > FaceScore(f));
}
