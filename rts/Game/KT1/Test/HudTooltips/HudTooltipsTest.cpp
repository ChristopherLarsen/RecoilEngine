/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudTooltips/Place.h"

#include <tuple>

using namespace KT1::Core::HudTooltips;

KT1_CASE("HUD-TOOLTIPS-PLACE", "above the control, below without room, centred and kept on screen") {
	auto [l, t] = Place({100, 200, 40, 20}, 60, 30, 1.0f, 1280, 720);
	KT1_CHECK(l == 90 && t == 164);
	std::tie(l, t) = Place({0, 10, 40, 20}, 60, 30, 1.0f, 1280, 720);
	KT1_CHECK(l == 0 && t == 36);
	std::tie(l, t) = Place({1270, 200, 10, 20}, 60, 30, 1.25f, 1280, 720);
	KT1_CHECK(l == 1220 && t == 162);
	KT1_CHECK(Title("Stop", "") == "Stop" && Title("Stop", "ctrl+s") == "Stop (Ctrl+S)");
	KT1_CHECK(Description("menu") == "Game menu." && Description("none").empty());
}
