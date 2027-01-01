/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"
#include "Game/KT1/Core/HudHelp/Help.h"

using namespace KT1::Core::HudHelp;

KT1_CASE("HUD-HELP-SEARCH", "every word of the query, a plus is a space, case is nothing") {
	KT1_CHECK(Matches("", "anything") && Matches("ctrl k", "Relation colours Interface ctrl+k") && Matches("CTRL+K", "x ctrl+k"));
	KT1_CHECK(!Matches("ctrl j", "Relation colours ctrl+k"));
}

KT1_CASE("HUD-HELP-CONTROL", "an action with its keys, the ring colours at the rings' key") {
	const auto bars = Control({"bars", "Interface", "", "Unit bars", {}}, {"ctrl+b", "f12"}, true);
	KT1_CHECK(bars.term == "Unit bars" && bars.text == "Interface: Ctrl+B, F12" && bars.search == "Unit bars Interface: Ctrl+B, F12 ctrl+b f12");
	KT1_CHECK(Control({"x", "Orders", "", "", {}}, {}, true).text == "Orders: unbound");
	const auto command = Control({"selectall", "Orders", "", "", {}}, {}, true);
	KT1_CHECK(command.term == "selectall" && Matches("selectall", command.search));
	const auto rings = Control({"ranges", "Interface", "", "Rings", {}}, {}, true);
	KT1_CHECK(rings.text.starts_with("Interface: unbound. Rings: orange direct fire, light orange indirect fire") && rings.text.ends_with("violet jamming"));
	KT1_CHECK(Legend(false).starts_with("Rings: red direct fire"));
}

KT1_CASE("HUD-HELP-UNIT", "a unit of the game, its facts in one line") {
	KT1::Core::HudKit::Def d;
	KT1_CHECK(!Unit(d, {}));
	d.title = "Tank";
	d.name = "tank1";
	d.tooltip = "Armoured support";
	d.ident = KT1::Test::Is("T1-LAND-TANK");
	d.metalCost = 50.0f;
	d.energyCost = 300.0f;
	d.buildTime = 200.0f;
	d.health = 310.0f;
	d.speed = 24.0f;
	const auto r = Unit(d, {});
	KT1_CHECK(r && r->detail == d.tooltip && Matches("armoured tank", r->search));
	KT1_CHECK(r && r->text.starts_with("Tank, tier 1, Human; cost 50 / 300, build time 200; health 310; speed 3.0; ") && r->text.ends_with("Cap Cost: 1"));
}
