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
KT1_CASE("HUD-TOOLTIPS-DELAY", "18-118: disabled and hidden controls, forced help, and the exact delay boundary") {
	KT1_CHECK(Allowed(false, true) && !Allowed(false, false));
	KT1_CHECK(Allowed(false, false, true) && !Allowed(true, true, true));
	KT1_CHECK(Ready(0, 0) && !Ready(0.59f, 0.6f) && Ready(0.6f, 0.6f));
}
KT1_CASE("HUD-TOOLTIPS-FADE", "tooltip.lua: the tip fades in over 0.25 s and stays at full opacity") {
	KT1_CHECK(Alpha(0) == 0.0f && Alpha(0.125f) == 0.5f && Alpha(0.25f) == 1.0f && Alpha(3) == 1.0f && Alpha(-1) == 0.0f);
}
KT1_CASE("HUD-TOOLTIPS-ACTIONS", "18-119/120: mouse gestures and the live order identifiers have help text") {
	for (const char* id: {"attack", "manualfire", "dive", "ping_attack"}) KT1_CHECK(Description(id).find("Right-click") != std::string::npos);
	KT1_CHECK(Description("drone_assist").find("Ctrl-click") != std::string::npos);
	for (const char* id: {"movestate", "pauseunit", "loadunits", "unloadunits", "ferry", "toggle_stealth", "cmd_upgrade_eng2"})
		KT1_CHECK(!Description(id).empty());
}
