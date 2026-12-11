/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 start marks, engine-free: who is labelled, the plaque's size, and when it shows whole. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only STARTMARKS-

#include "../KT1Test.h"

#include "Game/KT1/Core/HudMarks/Marks.h"

#include <map>
#include <vector>

using namespace KT1::Core::HudMarks;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
bool Allied12(int a, int b) { return (a == 1 && b == 2) || (a == 2 && b == 1); }

} // namespace

KT1_CASE("STARTMARKS-FILTER", "gaia, my own, an ally and a missing start are dropped; an observer sees the rest") {
	const std::vector<Army> armies{
		{0, true, "Gaia", {1.0f, 1.0f, 1.0f}, false},
		{1, false, "Me", {0.0f, 1.0f, 0.0f}, false},
		{2, false, "Ally", {0.0f, 0.0f, 1.0f}, false},
		{3, false, "FoeOne", {1.0f, 0.0f, 0.0f}, true},
		{4, false, "FoeTwo", {1.0f, 1.0f, 0.0f}, false},
		{5, false, "NoStart", {0.0f, 1.0f, 1.0f}, false},
	};
	const std::map<int, Spawn> spawned{{0, {0.0f, 0.0f, 0.0f}}, {1, {10.0f, 1.0f, 11.0f}}, {2, {20.0f, 2.0f, 21.0f}},
		{3, {30.0f, 3.0f, 31.0f}}, {4, {40.0f, 4.0f, 41.0f}}};
	const auto kept = SelectStartMarks(armies, spawned, false, 1, Allied12);
	KT1_CHECK_EQ(kept.size(), 2u);
	KT1_CHECK(kept[0].team == 3 && kept[1].team == 4);
	KT1_CHECK(kept[0].name == "FoeOne" && Near(kept[0].x, 30.0f) && Near(kept[0].y, 3.0f) && Near(kept[0].z, 31.0f));
	KT1_CHECK(Near(kept[0].rgb[0], 1.0f) && Near(kept[0].rgb[1], 0.0f) && Near(kept[0].rgb[2], 0.0f) && kept[0].hasIcon);
	KT1_CHECK(kept[1].name == "FoeTwo" && !kept[1].hasIcon);
	const auto all = SelectStartMarks(armies, spawned, true, 1, Allied12);
	KT1_CHECK_EQ(all.size(), 4u);
	KT1_CHECK(all[0].team == 1 && all[1].team == 2 && all[2].team == 3 && all[3].team == 4);
}

KT1_CASE("STARTMARKS-PLAQUE", "the plaque is the name and its pads, the icon a square as tall as the name") {
	const auto icon = PlaqueBox(80.0f, 12.5f, true);
	KT1_CHECK(Near(icon.w, 99.0f) && Near(icon.h, 17.0f));
	const auto none = PlaqueBox(80.0f, 12.5f, false);
	KT1_CHECK(Near(none.w, 84.5f) && Near(none.h, 17.0f));
}

KT1_CASE("STARTMARKS-VISIBLE", "flush with an edge is inside; a pixel out, or behind the camera, is hidden") {
	KT1_CHECK(FullyInside({10.0f, 10.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(FullyInside({0.0f, 0.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(FullyInside({700.0f, 550.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(!FullyInside({-1.0f, 10.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(!FullyInside({10.0f, -1.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(!FullyInside({701.0f, 550.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(!FullyInside({700.0f, 551.0f, 100.0f, 50.0f}, 800.0f, 600.0f));
	KT1_CHECK(!FullyInside({10.0f, 10.0f, 100.0f, 50.0f}, 800.0f, 600.0f, true));
}
