/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudBuildKeys Groups (hud_buildkeys.lua).

#include "../KT1Test.h"

#include "Game/KT1/Core/HudBuildKeys/Groups.h"

using namespace KT1::Core::HudBuildKeys;

namespace {
Table Sample() {
	Table t;
	t.groups = {{"power", "Power", {"PGEN", "HYDRO"}, {"ENG"}}, {"aa", "Anti-air", {"AA"}, {"AA"}}};
	t.wired = {{"a_pgen", {"power", "builder", 2}}, {"a_cmd", {"command", "start", 1}}};
	return t;
}
}

KT1_CASE("HUD-BUILDKEYS-PLACE", "the roster row decides, else the code's tokens and the path") {
	const auto t = Sample();
	const auto& g = t.groups[0];
	const auto w = t.Place(g, true, 5, {"a_pgen", "Generator", "T2-PGEN-A", true});
	KT1_CHECK(w && w->tier == 0 && w->rank == 2 && !t.Place(g, false, 5, {"a_pgen", "", "T2-PGEN-A", true}));
	const auto f = t.Place(g, true, 6, {"fix", "Hydro", "T1-HYDRO-X", true});
	KT1_CHECK(f && f->tier == 1 && f->rank == 2 && !t.Place(g, false, 6, {"fix", "", "T1-HYDRO-X", true}));
	KT1_CHECK(t.Place(g, false, 7, {"eng", "Engineer", "ENG", false})->tier == 9);
	KT1_CHECK(t.GroupOf({"a_pgen", "", "", true}) == "power" && t.GroupOf({"a_cmd", "", "T0-AA", true}).empty());
	KT1_CHECK(t.GroupOf({"x", "", "T3-AA-B", true}) == "aa" && t.GroupOf({"x", "", "T3-PD", true}).empty());
}
KT1_CASE("HUD-BUILDKEYS-ORDER", "tier, then rank, then the title") {
	std::vector<Item> v = {{1, 2, 1, "a"}, {2, 1, 2, "b"}, {3, 1, 2, "a"}, {4, 1, 1, "z"}};
	Table::Sort(v);
	KT1_CHECK(v[0].id == 4 && v[1].id == 3 && v[2].id == 2 && v[3].id == 1);
}
KT1_CASE("HUD-BUILDKEYS-CYCLE", "advances, wraps, steps back; restarts on another selection or after the reset time") {
	Cycle c;
	KT1_CHECK(c.Press("g", 1, 1, 3, false, 0) == 0 && c.Press("g", 1, 1, 3, false, 1) == 1 && c.Press("g", 1, 1, 3, true, 2) == 0);
	KT1_CHECK(c.Press("g", 1, 1, 3, true, 3) == 2 && c.Press("g", 1, 1, 3, false, 4) == 0);
	KT1_CHECK(c.Press("g", 2, 1, 3, false, 4) == 0 && c.Press("g", 2, 1, 3, false, 6.5f) == 0);
}
