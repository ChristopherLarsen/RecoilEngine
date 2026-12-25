/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudAlerts/Alerts.h"

using namespace KT1::Core::HudAlerts;

KT1_CASE("HUD-ALERTS-FOCUS", "18-070: a new view has its own targets and thresholds, with no stale click or spectator chat") {
	Alerts a;
	const Focus playing{2, false, false}, watching{3, true, false}, everyone{3, true, true};
	KT1_CHECK(playing.CanShare(2) && !playing.CanShare(3) && !playing.CanShare(-1));
	KT1_CHECK(watching.Watches(3) && !watching.Watches(2) && !watching.CanShare(3));
	KT1_CHECK(!everyone.Watches(3) && !everyone.CanShare(3));
	KT1_CHECK(!a.Refocus(playing));
	a.Remember("attack", {1, 2, 3}, 0.0f);
	KT1_CHECK(a.Raise("attack", "First", "critical", {}, 0.0f) && a.Jump(0.0f).first);
	const int old = a.Rows().front().id;
	KT1_CHECK(a.CommanderStep(5, 0.4f) == 50 && a.Cap(10, 10, 0.0f));
	KT1_CHECK(!a.Refocus(playing) && !a.Raise("attack", "Duplicate", "", {}, 0.1f));
	KT1_CHECK(a.Refocus(watching) && !a.Jump(0.2f).target && a.Rows().empty());
	KT1_CHECK(a.Raise("attack", "New", "", {}, 0.2f) && !a.Find(old));
	KT1_CHECK(a.CommanderStep(5, 0.4f) == 50 && a.Cap(10, 10, 0.2f));
	a.Remember("attack", {4, 5, 6}, 0.2f);
	KT1_CHECK(a.Jump(0.3f).first && a.Refocus(everyone) && a.Live(0.4f).empty());
}
KT1_CASE("HUD-ALERTS-REPLACEMENT", "upgrading a structure emits a single upgrade message and leaves unrelated losses alone") {
	StructureChanges changes;
	changes.lost.emplace(0, Pos{1, 0, 2});
	changes.lost.emplace(7, std::nullopt);
	changes.built = {{8, "Replacement", {}}, {9, "Ordinary", {}}};
	std::vector<int> upgrades, builds, losses;
	changes.Dispatch([](int id) { return id == 8 ? std::optional<float>(0) : std::nullopt; },
		[&](const auto& item, bool upgraded) { (upgraded ? upgrades : builds).push_back(item.unit); },
		[&](int id, const auto&) { losses.push_back(id); });
	KT1_CHECK(upgrades == std::vector<int>{8} && builds == std::vector<int>{9} && losses == std::vector<int>{7});
	KT1_CHECK(changes.built.empty() && changes.lost.empty());
}

KT1_CASE("HUD-ALERTS-MESSAGES", "18-072: custom wording stays inside the edit field, with the original voice cue") {
	const auto rml = MessagesRml([](const char*) { return "Say \"Move\" <A&B>"; },
		[](const char* key) { return std::string_view(key) == "base_attack"; });
	KT1_CHECK(rml.find("value=\"Say &quot;Move&quot; &lt;A&amp;B&gt;\"") != std::string::npos);
	KT1_CHECK(rml.find("id=\"na-1\">Me<") != std::string::npos && rml.find("id=\"na-2\">Allies<") != std::string::npos);
	KT1_CHECK(DefaultText("base_attack") == "Base under attack" && DefaultText("units_attack") == "Units under attack");
}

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

KT1_CASE("HUD-ALERTS-COMMANDER", "SF1: the commander's row warns of any damage, whoever did it; other units leave out friendly fire") {
	KT1_CHECK(WarnsOfHit(true, 1.0f, false) && WarnsOfHit(true, 1.0f, true) && !WarnsOfHit(true, 0.0f, false));
	KT1_CHECK(WarnsOfHit(false, 1.0f, false) && !WarnsOfHit(false, 1.0f, true));
	Alerts a;
	constexpr float LATE = 7200.0f;   // two hours in: seconds as float are coarse
	KT1_CHECK(a.Raise("commander_attack", "Hit", "", {}, 3.0f, LATE + 0.1f) && !a.Raise("commander_attack", "Hit", "", {}, 90.0f, LATE + 14.9f));
	KT1_CHECK(a.Raise("commander_attack", "Hit", "", {}, 91.0f, LATE + 15.1f));
	KT1_CHECK(a.Raise("commander_attack", "Hit", "", {}, 92.0f, 5.0f));   // an earlier game was loaded
}

KT1_CASE("HUD-ALERTS-ECONOMY", "18-016: throttle a repeated warning without masking other resources or escalation") {
	Alerts alerts;
	KT1_CHECK(alerts.Raise("resource:power_low", "Power low", "caution", {}, 0.0f));
	KT1_CHECK(alerts.Raise("resource:material_storage_full", "Material storage full", "", {}, 0.0f));
	KT1_CHECK(!alerts.Raise("resource:power_low", "Power low", "caution", {}, 1.0f));
	KT1_CHECK(alerts.Raise("resource:power_depleted", "Power depleted", "critical", {}, 1.0f));
	KT1_CHECK(alerts.Raise("resource:material_depleted", "Material depleted", "critical", {}, 1.0f));
	KT1_CHECK(alerts.Raise("resource:power_low", "Power low", "caution", {}, Throttle("resource")));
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

KT1_CASE("HUD-ALERTS-QUIET", "UI25: the alerts the original only voices or never shows keep their throttle but no row; the unit cap keeps its row (lua.nx2:lua/aibrain.lua VOSounds)") {
	KT1_CHECK(RowExtra("attack") && RowExtra("commander_attack") && RowExtra("resource:power_low") && RowExtra("transport_full"));
	KT1_CHECK(!RowExtra("unit_cap") && !RowExtra("refused") && !RowExtra("norush_end") && !RowExtra("screenshot"));
	Alerts a;
	KT1_CHECK(a.Raise("commander_attack", "Commander under attack", "caution", Pos{1, 2, 3}, 0.0f, 0.0f, true) && a.Rows().empty());
	KT1_CHECK(!a.Raise("commander_attack", "Commander under attack", "caution", {}, 1.0f, 1.0f, true));   // the voice's 15 s lock holds
	KT1_CHECK(a.Raise("unit_cap", "Unit cap reached", "caution", {}, 2.0f) && a.Rows().size() == 1);
}
