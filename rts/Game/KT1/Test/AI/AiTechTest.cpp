/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases: extractor upgrades and the tech path (port 14-075).

#include "Game/KT1/Core/AI/AiTech.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::AI::Tech;

KT1_CASE("AI-TECH-MEX", "14-075: the first gate that opens upgrades the nearest lowest-tier extractor; one at a time early") {
	std::vector<Mex> m = {{1, 1, 100, 0}, {2, 1, 20, 0}, {3, 2, 5, 0}};
	Economy e;
	e.time = 300; e.massIncome = 15; e.energyIncome = 150; e.massEff = 1; e.energyEff = 1.5f;   // DESIGN: test scene
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), -1);   // no gate open yet
	e.time = 500; e.massIncome = 24; e.energyIncome = 200;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), 2);
	m[1].upgrading = true;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), -1);   // one upgrading already
	e.massIncome = 40; e.energyIncome = 300; e.massEff = 0.8f;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), 1);    // the time-exempt "two" gate
	e.lowPower = true;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), -1);
}

KT1_CASE("AI-TECH-MEX3", "14-075: a second-tier extractor goes to the third tier only with a higher-tier generator") {
	std::vector<Mex> m = {{7, 2, 0, 0}};
	Economy e;
	e.massIncome = 60; e.energyIncome = 950; e.massEff = 1; e.energyEff = 1.3f;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), -1);
	e.power2 = true;
	KT1_CHECK_EQ(PickMexUpgrade(e, m, 0, 0), 7);
}

KT1_CASE("AI-TECH-PATH", "AI-012 R2: economy 2, factory 2, unit 2, factory 3, unit 3, giant, in that order") {
	Have h;
	KT1_CHECK(NextStep(h) == Step::Eco2);
	h.eco2 = 1; KT1_CHECK(NextStep(h) == Step::Factory2);
	h.fac2 = 1; KT1_CHECK(NextStep(h) == Step::Units2);
	h.units2 = 3; KT1_CHECK(NextStep(h) == Step::Factory3);
	h.fac3 = 1; KT1_CHECK(NextStep(h) == Step::Units3);
	h.units3 = 1; KT1_CHECK(NextStep(h) == Step::Done);
	h.giantOffered = true; KT1_CHECK(NextStep(h) == Step::Giant);
	KT1_CHECK(!TierAllowed(3, 2));
	KT1_CHECK(TierAllowed(2, 2));
}
