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
KT1_CASE("HUD-TOOLTIPS-UPGRADES", "an upgrade's own words; the general sentence without them; a removal keeps its own") {
	std::string asked;
	const auto text = [&](const std::string& key) {
		asked = key;
		return key == "hud.upgrade_tip.heatsink" ? std::string("Doubles the rate of fire.") : std::string();
	};
	KT1_CHECK(Description("cmd_upgrade_heatsink", text) == "Doubles the rate of fire.");
	KT1_CHECK(Description("cmd_upgrade_HEATSINK", text) == "Doubles the rate of fire.");
	KT1_CHECK(Description("cmd_upgrade_gun", text) == Description("cmd_upgrade_gun") && asked == "hud.upgrade_tip.gun");
	KT1_CHECK(Description("cmd_upgrade_gun") == "Install this upgrade on the selected units.");
	asked.clear();
	KT1_CHECK(Description("cmd_upgrade_remove_left", text) == "Remove the upgrade installed in this slot." && asked.empty());
	KT1_CHECK(Description("menu", text) == "Game menu." && asked.empty());
}
KT1_CASE("HUD-TOOLTIPS-ACTIONS", "18-119/120: mouse gestures and the live order identifiers have help text") {
	for (const char* id: {"attack", "manualfire", "dive", "ping_attack"}) KT1_CHECK(Description(id).find("Right-click") != std::string::npos);
	for (const char* id: {"drone_assist", "silobuild"}) KT1_CHECK(Description(id).find("Right-click") != std::string::npos);
	for (const char* id: {"pauseunit", "loadunits", "unloadunits", "ferry", "toggle_stealth", "cmd_upgrade_eng2"})
		KT1_CHECK(!Description(id).empty());
	KT1_CHECK(Description("movestate").empty());   // audit-order-panel: no movement stance, as the original
}
