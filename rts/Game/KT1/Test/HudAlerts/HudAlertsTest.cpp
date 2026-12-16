/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudAlerts/Alerts.h"

using namespace KT1::Core::HudAlerts;

KT1_CASE("HUD-ALERTS-TRANSPORT", "first refusal without a previous rule, repeat polls, later refusals and stale notes") {
	std::map<int, float> seen;
	KT1_CHECK(!NewRefusal(seen, 1, 0, 300, 30));
	KT1_CHECK(NewRefusal(seen, 1, 303, 330, 30));
	seen[1] = 303;
	KT1_CHECK(!NewRefusal(seen, 1, 303, 360, 30));
	KT1_CHECK(NewRefusal(seen, 1, 350, 360, 30));
	KT1_CHECK(!NewRefusal(seen, 2, 303, 600, 30));
	Alerts a;
	KT1_CHECK(a.Raise("transport_full", "Transport full", "caution", {}, 0.0f));
	KT1_CHECK(!a.Raise("transport_full", "Transport full", "caution", {}, 1.0f));
	KT1_CHECK(a.Raise("transport_full", "Transport full", "caution", {}, Throttle("transport_full")));
}

KT1_CASE("HUD-ALERTS-ROWS", "throttles, the row limit, expiry and the markup") {
	Alerts a;
	KT1_CHECK(a.Raise("attack", "Units under attack", "caution", Pos{1, 2, 3}, 0.0f) && !a.Raise("attack", "x", "caution", {}, 19.0f));
	KT1_CHECK(a.Raise("commander_lost", "Commander <x>", "critical", {}, 1.0f));
	KT1_CHECK(a.Rml().find("<div class=\"alert caution pos\" id=\"al-1\">") != std::string::npos && a.Rml().find("&lt;x&gt;") != std::string::npos);
	KT1_CHECK(!a.Expire(6.0f) && a.Expire(6.5f) && a.Rows().size() == 1 && !a.Expire(99.0f));
	for (int i = 0; i < 5; ++i) a.Raise("built", std::to_string(i), "", {}, 10.0f);
	KT1_CHECK(a.Rows().size() == MAX_SHOWN && a.Rows().front().text == "1");
}
KT1_CASE("HUD-ALERTS-JUMP", "merging by place and the jump sequence from the newest") {
	Alerts a;
	a.Remember("attack", {0, 0, 0}, 0.0f);
	a.Remember("attack", {100, 0, 0}, 5.0f);
	KT1_CHECK(a.Live(5.0f).size() == 1 && a.Live(5.0f)[0].pos.x == 100.0f);
	a.Remember("attack", {1000, 0, 0}, 6.0f);
	a.Remember("attack", {1000, 0, 0}, 17.0f);
	KT1_CHECK(a.Live(17.0f).size() == 3);
	auto j = a.Jump(18.0f);
	KT1_CHECK(j.first && j.target->pos.x == 1000.0f);
	j = a.Jump(20.0f);
	j = a.Jump(22.0f);
	KT1_CHECK(!j.first && j.target->pos.x == 100.0f);
	KT1_CHECK(a.Jump(27.0f).first && !a.Jump(500.0f).target);
}
KT1_CASE("HUD-ALERTS-ONCE", "commander steps announce the lowest crossed once; the cap once until it drops") {
	Alerts a;
	KT1_CHECK(!a.CommanderStep(1, 0.8f));
	KT1_CHECK(a.CommanderStep(1, 0.4f).value() == 50);
	KT1_CHECK(!a.CommanderStep(1, 0.45f));
	KT1_CHECK(a.CommanderStep(1, 0.01f).value() == 5);
	KT1_CHECK(a.Cap(10.0f, 10.0f, 0.0f) && !a.Cap(11.0f, 10.0f, 1.0f) && !a.Cap(9.0f, 10.0f, 2.0f) && !a.Cap(10.0f, 10.0f, 3.0f) && a.Cap(10.0f, 10.0f, 61.0f));
}
