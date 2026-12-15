/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudQuick/Actions.h"
#include "Game/KT1/Core/HudQuick/Strip.h"
#include <array>

using namespace KT1::Core::HudQuick;

KT1_CASE("HUD-QUICK-GESTURES", "the published and alternate profiles retain separate wrap and gesture policies") {
	const std::array units{11, 31, 48};
	Cursor next, wrap;
	for (const auto unit: units) {
		next.Consider(unit, unit, 11);
		wrap.Consider(unit, unit, 48);
	}
	KT1_CHECK(next.First() && *next.First() == 11 && next.Next() == 31 && wrap.Next() == 11);
	const auto right = Click(next, Button::Right, true, true, false, false);
	KT1_CHECK(right && right->focus == 31 && right->all && right->zoom && right->advance && !right->screen);
	KT1_CHECK(!Click(next, Button::Middle, true, false, false, false));
	const auto middle = Click(next, Button::Middle, true, false, false, true);
	KT1_CHECK(middle && middle->screen && middle->all && !middle->zoom && middle->advance);
	const auto ours = Click(next, Button::Left, false, false, true, false);
	KT1_CHECK(ours && ours->focus == 11 && ours->all && ours->zoom && !ours->advance);
}

KT1_CASE("HUD-QUICK-RANK", "equal ranks retain earlier candidates and normal factory tiers take priority") {
	RankedChoice choice;
	choice.Consider(10, FacePriority(4, "land", true, true));
	choice.Consider(11, FacePriority(1, "air", false, true));
	choice.Consider(12, FacePriority(1, "land", false, true));
	choice.Consider(13, FacePriority(1, "land", false, true));
	KT1_CHECK(choice.best && *choice.best == 12);
	RankedChoice nearest;
	nearest.Consider(5, -40.0f);
	nearest.Consider(8, -24.0f);
	nearest.Consider(3, -24.0f);
	KT1_CHECK(nearest.best && *nearest.best == 8);
}

KT1_CASE("HUD-QUICK-PLACEMENT", "an occupied band cannot move the fixed pin up and can shed lower buttons") {
	const auto open = Place(720.0f, 1.0f, 0.0f, 720.0f, 5);
	const auto occupied = Place(720.0f, 1.0f, 320.0f, 470.0f, 5);
	KT1_CHECK(open.top == 238.0f && open.fit == 9.0f);
	KT1_CHECK(occupied.top == 328.0f && occupied.fit == 2.0f);
}

KT1_CASE("HUD-QUICK-STRIP", "the kinds, a unit's domain and tier, the flyout and the badge") {
	Def nav;
	nav.factory = true;
	KT1_CHECK(Relevant(nav));
	Def station = nav;
	station.builder = true;
	station.params["spc_drones"] = "2";
	KT1_CHECK(!station.ProductionFactory() && !Relevant(station));
	nav.params["eco_code"] = "T2-FAC-NAV-A";
	KT1_CHECK(Domain(nav, nullptr) == "naval" && Tier(nav) == 2.0f);
	Def land, ship;
	ship.params["eco_mode"] = "submarine";
	KT1_CHECK(Domain(land, nullptr) == "land" && Domain(land, &ship) == "naval");
	ship.canFly = true;
	KT1_CHECK(Domain(land, &ship) == "air");
	land.params["tier"] = "S";
	land.params["eco_code"] = "T3-X";
	KT1_CHECK(Tier(land) == 3.0f);            // a tier that is no number falls to the code
	Def gate;
	gate.name = "T3Gateway";
	KT1_CHECK(Excluded(gate) && !Excluded(land));
	KT1_CHECK(FlyEntries("builders").size() == 3 && FlyEntries("factories").size() == 9);
	const auto air = FlyEntries("fac_air");
	KT1_CHECK(air.size() == 3 && air[1].key == "air2" && air[1].label == "Air 2");
	KT1_CHECK(Count(99) == "99" && Count(100) == "99+");
	KT1_CHECK(KindTip(KINDS_ONE[1], 4, false).title == "Idle engineers: 4");
	KT1_CHECK(HealthBar(0.299f, false).find("critical") != std::string::npos);
}
