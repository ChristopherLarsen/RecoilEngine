/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/Menu.h"

using namespace KT1::Core::HudBuild;

namespace {
Def Make(float metal, float energy, float time, float health) {
	Def d;
	d.title = "Extractor";
	d.metalCost = metal;
	d.energyCost = energy;
	d.buildTime = time;
	d.health = health;
	return d;
}
}

KT1_CASE("BCARD-01", "an upgrade card shows the target's whole price and time; a differential target's price less the source's") {
	const Def from = Make(50, 360, 60, 600);
	Def to = Make(900, 5400, 1000, 1500);
	CardContext c;
	c.builder = true;
	c.buildSpeed = 10;
	c.from = &from;
	const auto whole = Card(to, c);                                  // nx2 game.lua:57: not flagged, nothing taken off
	KT1_CHECK(whole.find("Material 900") != std::string::npos);
	KT1_CHECK(whole.find("Power 5,400") != std::string::npos);
	KT1_CHECK(whole.find("Build time 01:40") != std::string::npos);
	to.params["eco_upgrade_differential"] = "1";
	const auto part = Card(to, c);                                   // nx2 game.lua:60-61
	KT1_CHECK(part.find("Material 850") != std::string::npos);
	KT1_CHECK(part.find("Power 5,040") != std::string::npos);
	KT1_CHECK(part.find("Build time 01:40") != std::string::npos);   // nx2 game.lua:54,73: never reduced
	c.from = nullptr;
	KT1_CHECK(Card(to, c).find("Material 900") != std::string::npos);
	Def extractor = from;                                            // UEB1103:78 BuildRate 10, no engine build speed
	extractor.params["eco_build_rate"] = "10";
	c.from = &extractor;
	c.buildSpeed = 0;
	KT1_CHECK(Card(to, c).find("Build time 01:40") != std::string::npos);
}

KT1_CASE("BCARD-02", "time reads 00:00 two-digit minutes; health on every card") {
	KT1_CHECK_EQ(MinutesSeconds(65.0f), std::string("01:05"));
	KT1_CHECK_EQ(MinutesSeconds(0.2f), std::string("00:01"));
	KT1_CHECK_EQ(MinutesSeconds(725.0f), std::string("12:05"));
	const Def d = Make(50, 360, 60, 600);
	CardContext c;
	KT1_CHECK(Card(d, c).find("Health 600") != std::string::npos);
	const Def big = Make(10, 10, 10, 10);
	Def cheap = Make(100, 100, 100, 10);
	Def small = big;
	small.params["eco_upgrade_differential"] = "1";
	c.builder = true;
	c.buildSpeed = 1;
	c.from = &cheap;                                // a source dearer than the target: never negative
	KT1_CHECK(Card(small, c).find("Material 0.0 ") != std::string::npos);
}

KT1_CASE("BCARD-ABILITIES", "PARITY:lua ui/game/unitviewDetail.lua:707-712: the card lists the unit's own ability labels") {
	Def d = Make(1, 1, 1, 1);
	d.canFly = true;
	CardContext c;
	const auto line = [&](const std::string& text) { return Card(d, c).find("dc-ability\">" + text + "</div>") != std::string::npos; };
	KT1_CHECK(line("flies"));                       // none listed: read off the definition
	d.params["abilities"] = "air_defence,radar";
	KT1_CHECK(line("air defence") && line("radar") && line("flies"));   // no string: the key itself
	c.tr = [](const std::string& key, const KT1::Core::HudKit::TextArgs&) { return key == "hud.ability.radar" ? std::string("Radar") : std::string(); };
	KT1_CHECK(line("air defence") && line("Radar"));
}
