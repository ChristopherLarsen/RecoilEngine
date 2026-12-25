/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Test/KT1Test.h"
#include <set>

using namespace KT1::Core::HudKit;

KT1_CASE("HUD-INFO-BLUEPRINT", "the factory queue uses the original icon and unit cards show fractional cap cost") {
	Def d;
	KT1_CHECK(d.IconPath(nullptr).empty());
	d.iconType = "land_direct_1_a";
	KT1_CHECK(d.IconPath(nullptr) == "icons/land_direct_1_a.png");
	const auto original = d.iconType;
	d.iconType = "transparent";
	KT1_CHECK(d.IconPath(&original) == "icons/land_direct_1_a.png");
	KT1_CHECK(MetaLines(d, {}).back() == "Cap Cost: 1");
	d.params["cap_cost"] = "0.1";
	KT1_CHECK(MetaLines(d, {}).back() == "Cap Cost: 0.1");
	d.params["cap_cost"] = "1.025";
	KT1_CHECK(MetaLines(d, {}).back() == "Cap Cost: 1.025");
	d.params["cap_exempt"] = "1";
	KT1_CHECK(MetaLines(d, {}).back() == "Cap Cost: 0");
}

KT1_CASE("HUD-INFO-UPGRADES", "visible upgrades retain slot order and use installation icons, unseen lists leave no row") {
	using KT1::Core::HudOrders::InstalledRow;
	KT1_CHECK(InstalledRow("").empty() && InstalledRow(", ,").empty());
	const auto row = InstalledRow("SHIELD, eng3, <new>");
	KT1_CHECK(row.find("ic-mod-shield") < row.find("ic-mod-eng3") && row.find("ic-mod-eng3") < row.find("ic-upgrade\""));
	KT1_CHECK(row.find("&lt;new&gt;") != std::string::npos && row.find("<new>") == std::string::npos);
	// the player reads the text of "hud.upgrade.<id>"; an id without one shows as it is, and the icon stays the id's
	const auto text = [](const std::string& key) { return std::string(key == "hud.upgrade.shield" ? "Shield & <more>" : ""); };
	const auto named = InstalledRow("SHIELD, eng3", text);
	KT1_CHECK(named.find("Shield &amp; &lt;more&gt;</span>") != std::string::npos && named.find("SHIELD") == std::string::npos);
	KT1_CHECK(named.find("ic-mod-shield") != std::string::npos && named.find(">eng3</span>") != std::string::npos);
}

KT1_CASE("HUD-INFO-01", "figures, rates and abilities read as unit_info.lua's") {
	KT1_CHECK(CardFigure(123.4f) == "123" && CardFigure(12.34f) == "12.3" && CardFigure(1.0f) == "1.00");
	const auto metal = [](float v) { return SignedFigure(v, COARSE_MATERIAL); };
	const auto power = [](float v) { return SignedFigure(v, COARSE_POWER); };
	KT1_CHECK(metal(-2.0f) == "-2" && metal(0.0f) == "+0" && metal(-0.0001f) == "+0");   // PARITY:UI21 unitview.lua:138-195
	KT1_CHECK(metal(1.25f) == "+1.25" && metal(7.26f) == "+7.3" && metal(20.0f) == "+20" && metal(33.75f) == "+33.8" && metal(-350.4f) == "-350");
	KT1_CHECK(power(1.25f) == "+1.2" && power(-20.0f) == "-20" && power(12.34f) == "+12.3" && power(2500.0f) == "+2500");
	KT1_CHECK(InfoNumber(30.0f) == "30" && InfoNumber(2.5f) == "2.500");
	Def d;
	KT1_CHECK(RateLine(d).empty());
	d.buildSpeed = 30.0f;
	d.repairSpeed = 30.0f;   // the build rate again: not named
	d.reclaimSpeed = 15.0f;
	d.canCloak = true;
	KT1_CHECK(RateLine(d) == "Build rate 30/s  Reclaim rate 15/s");
	const auto a = Abilities(d, {});
	KT1_CHECK(a.size() == 3 && a[0].key == "build" && a[1].text == "15/s" && a[2].label == "Cloak");
}

KT1_CASE("HUD-INFO-ROSTER", "02-006: map unit radii and slot counts replace engine placeholders") {
	Def d;
	d.radar = 720;
	d.params["int_sonar"] = "60";
	d.transportCapacity = 255;
	d.params["spc_dock_slots"] = "4";
	const auto a = Abilities(d, {});
	KT1_CHECK(a.size() == 2 && a[0].text == "90" && a[1].text == "60");
	d.params = {{"spc_transport", "1"}, {"spc_slots_small", "4"}, {"spc_slots_medium", "1"}};
	const auto b = Abilities(d, {});
	KT1_CHECK(b.size() == 2 && b[1].text == "S 4 / M 1 / L 0");
}

KT1_CASE("HUD-INFO-02", "orders, held lines and the veterancy section") {
	KT1_CHECK(std::string(NamedOrder(25, true)->label) == "Assist" && std::string(NamedOrder(25, false)->label) == "Guard");
	KT1_CHECK(NamedOrder(9999, false) == nullptr);
	KT1_CHECK(std::string(NamedOrder(39415, false)->label) == "Guard");
	KT1_CHECK(HeldLine(2.0f, 1.0f, 50.0f) == "Held: paused" && HeldLine({}, 1.0f, 50.0f) == "Reclaim stopped: store full");
	KT1_CHECK(HeldLine({}, {}, 99.9f) == "Stalled: work at 99 %" && HeldLine({}, {}, 100.0f).empty());
	KT1_CHECK(VeteranSection({}).empty());
	KT1_CHECK(VeteranSection({1.0f, 30.0f, 20.0f, 40.0f}).find("width: 50%") != std::string::npos);
	{   // PARITY unitview.lua vetIcons: one star image per level
		const auto three = VeteranSection({3.0f, 30.0f, 20.0f, 40.0f});
		size_t n = 0;
		for (size_t at = three.find("vet_star.png"); at != std::string::npos; at = three.find("vet_star.png", at + 1)) ++n;
		KT1_CHECK_EQ(n, size_t(3));
	}
	KT1_CHECK(VeteranSection({5.0f, 90.0f, 80.0f, 0.0f}).find("Mass killed  90") != std::string::npos);
	KT1_CHECK(VeteranSection({1.0f, 5.0f, 0.0f, {}}).find("ic-vet-bar") == std::string::npos);
	KT1_CHECK(VeteranSection({1.0f, 30.0f, 20.0f, 40.0f}).find("Veterancy  30/40") != std::string::npos);
	KT1_CHECK(VeteranSection({0.0f, 0.0f, 0.0f, 120.0f}).find("Veterancy  0/120") != std::string::npos);   // shown from zero, as the original
	KT1_CHECK(VetFigure(12345.0f, 20000.0f) == "12.3K" && VetFigure(250000.0f, 300000.0f) == "250K" && VetFigure(1500000.0f, 2000000.0f) == "1.50M");
	KT1_CHECK(HealthLine(600.4f, 1000.0f, 2.9f, true) == "600 / 1000 +2/s" && HealthLine(10.0f, 10.0f, 0.0f, true) == "10 / 10 +0/s");
	KT1_CHECK(HealthLine(600.4f, 1000.0f, 2.9f, false) == "600 / 1000");        // PARITY:UI21 the plain view has no rate
	KT1_CHECK(ShieldLine(0.5f, 600.0f, 5.0f, false).empty() && ShieldLine(0.5f, 0.0f, 5.0f, true).empty());
	KT1_CHECK(ShieldLine(0.5f, 600.0f, 5.0f, true) == "Shield 300 / 600 +5/s" && ShieldLine(1.0f, 600.0f, 0.0f, true) == "Shield 600 / 600");
}

KT1_CASE("HUD-INFO-03", "silo text, ages, name lists and shields") {
	const auto full = SiloOf({"strategic missile", 2.0f, 2.0f, 0.4f});
	KT1_CHECK(full.state == "full" && full.part == 1.0f && full.line == "Strategic missiles 2 / 2");
	KT1_CHECK(SiloOf({"", 0.0f, 3.0f, 0.456f}).word == "building 45%");
	KT1_CHECK(SiloOf({"", 0.0f, 3.0f, 0.0f, false, false}).word == "build off");
	const auto paused = SiloOf({"", 1.0f, 3.0f, 0.375f, true, true});
	const auto stopped = SiloOf({"", 1.0f, 3.0f, 0.375f, false, false});
	KT1_CHECK(paused.word == "paused" && paused.part == 0.375f);
	KT1_CHECK(stopped.word == "build off" && stopped.part == paused.part);
	KT1_CHECK(SiloOf({"", 3.0f, 3.0f, 0.0f, true, false}).word == "full");
	KT1_CHECK(Age(1.0f) == "just now" && Age(89.0f) == "89 s ago" && Age(120.0f) == "2 min ago");
	KT1_CHECK(NameList({"Tank", "Engineer", "Tank"}) == "Tank x2, Engineer");
	KT1_CHECK(!ShieldFill(50.0f, 0.0f, true) && ShieldFill(50.0f, 100.0f, true) == 0.5f && ShieldFill(50.0f, 100.0f, false) == 0.0f);
}

KT1_CASE("HUD-INFO-04", "commands keep their places and overflow only the contextual row") {
	using namespace KT1::Core::HudUnitPanel;
	const auto slots = Arrange({"repair", "guard", "move", "toggle_shield", "manualfire", "firestate", "reclaim", "capture", "extra", "other", "last", "more"});
	KT1_CHECK(slots[0] == 13 && slots[1] == 5 && slots[2] == 1 && slots[5] == 6);
	KT1_CHECK(slots[6] == 11 && slots[7] == 12);
	KT1_CHECK(slots[3] != slots[4] && slots[11] >= 14);
	KT1_CHECK(HasOverflow(slots));
	KT1_CHECK(!HasOverflow(Arrange({"move", "firestate", "repair"})));
	KT1_CHECK(std::set<int>(slots.begin(), slots.end()).size() == slots.size());
}
KT1_CASE("HUD-CARD-ENEMY-ECONOMY", "audit-unit-rollover: the hover card shows economy and kills for any seen unit, none out of sight") {
	KT1_CHECK(CardShowsEconomy(true, false, false) && CardShowsEconomy(false, true, false) && CardShowsEconomy(false, false, true));
	KT1_CHECK(!CardShowsEconomy(false, false, false));
}
KT1_CASE("HUD-CARD-ECONOMY-ZERO", "audit-unit-rollover: a resource the unit neither makes nor uses has no figure on the hover card") {
	KT1_CHECK(EconomyRow({}, {}).empty());
	const auto metal = EconomyRow({2.0f, 0.0f}, {});
	KT1_CHECK(metal.find("Material +2<") != std::string::npos && metal.find("Power") == std::string::npos);
	const auto power = EconomyRow({}, {0.0f, 20.0f});
	KT1_CHECK(power.find("Power -20<") != std::string::npos && power.find("Material") == std::string::npos);
	KT1_CHECK(EconomyRow({3.0f, 3.0f}, {}).find("Material +0<") != std::string::npos);   // balanced is still a flow
}
