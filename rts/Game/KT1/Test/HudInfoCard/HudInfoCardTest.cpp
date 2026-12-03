/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Core/HudKit/UnitInfo.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::HudKit;

KT1_CASE("HUD-INFO-01", "figures, rates and abilities read as unit_info.lua's") {
	KT1_CHECK(CardFigure(123.4f) == "123" && CardFigure(12.34f) == "12.3" && CardFigure(1.0f) == "1.00");
	KT1_CHECK(SignedFigure(-2.0f) == "-2.00" && SignedFigure(0.0f) == "+0.00");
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

KT1_CASE("HUD-INFO-02", "orders, held lines and the veterancy section") {
	KT1_CHECK(std::string(NamedOrder(25, true)->label) == "Assist" && std::string(NamedOrder(25, false)->label) == "Guard");
	KT1_CHECK(NamedOrder(9999, false) == nullptr);
	KT1_CHECK(HeldLine(2.0f, 1.0f, 50.0f) == "Held: paused" && HeldLine({}, 1.0f, 50.0f) == "Reclaim stopped: store full");
	KT1_CHECK(HeldLine({}, {}, 99.9f) == "Stalled: work at 99 %" && HeldLine({}, {}, 100.0f).empty());
	KT1_CHECK(VeteranSection({}).empty());
	KT1_CHECK(VeteranSection({1.0f, 30.0f, 20.0f, 40.0f}).find("width: 50%") != std::string::npos);
	KT1_CHECK(VeteranSection({5.0f, 90.0f, 80.0f, 0.0f}).find("Level 5  (max)") != std::string::npos);
	KT1_CHECK(VeteranSection({1.0f, 5.0f, 0.0f, {}}).find("ic-vet-bar") == std::string::npos);
}

KT1_CASE("HUD-INFO-03", "silo text, ages, name lists and shields") {
	const auto full = SiloOf({"strategic missile", 2.0f, 2.0f, 0.4f});
	KT1_CHECK(full.state == "full" && full.part == 1.0f && full.line == "Strategic missiles 2 / 2");
	KT1_CHECK(SiloOf({"", 0.0f, 3.0f, 0.456f}).word == "building 45%");
	KT1_CHECK(SiloOf({"", 0.0f, 3.0f, 0.0f, false, false}).word == "build off");
	KT1_CHECK(Age(1.0f) == "just now" && Age(89.0f) == "89 s ago" && Age(120.0f) == "2 min ago");
	KT1_CHECK(NameList({"Tank", "Engineer", "Tank"}) == "Tank x2, Engineer");
	KT1_CHECK(!ShieldFill(50.0f, 0.0f, true) && ShieldFill(50.0f, 100.0f, true) == 0.5f && ShieldFill(50.0f, 100.0f, false) == 0.0f);
}

KT1_CASE("HUD-INFO-04", "the order bar fits its tiles, centred") {
	using namespace KT1::Core::HudUnitPanel;
	KT1_CHECK(TileLeft(0) == 284 && TileLeft(1) == 324);
	KT1_CHECK(Box(0).width == 286 && Box(0).marginLeft == -143);
	KT1_CHECK(Box(2).width == 366 && Box(2).marginLeft == -183);
}
