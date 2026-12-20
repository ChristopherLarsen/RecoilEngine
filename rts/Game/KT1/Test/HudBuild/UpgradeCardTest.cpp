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

KT1_CASE("BCARD-01", "an upgrade card shows the cost and time less the source's") {
	const Def from = Make(50, 360, 60, 600);
	const Def to = Make(900, 5400, 1000, 1500);
	CardContext c;
	c.builder = true;
	c.buildSpeed = 10;
	c.from = &from;
	const auto rml = Card(to, c);
	KT1_CHECK(rml.find("Material 850") != std::string::npos);
	KT1_CHECK(rml.find("Power 5040") != std::string::npos);
	KT1_CHECK(rml.find("Build time 01:34") != std::string::npos);   // 940 / 10 s
	c.from = nullptr;
	KT1_CHECK(Card(to, c).find("Material 900") != std::string::npos);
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
	c.builder = true;
	c.buildSpeed = 1;
	c.from = &cheap;                                // a source dearer than the target: never negative
	KT1_CHECK(Card(big, c).find("Material 0.0 ") != std::string::npos);
}
