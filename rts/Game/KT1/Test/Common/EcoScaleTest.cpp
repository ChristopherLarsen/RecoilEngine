/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The scale of the economy's amounts (Core/Common/EcoScale.h) and how an amount reads (Core/HudKit/Amount.h).

#include "../KT1Test.h"
#include "Game/KT1/Core/BuildSteps/Work.h"
#include "Game/KT1/Core/Common/EcoScale.h"
#include "Game/KT1/Core/Economy/EnergyReturn.h"
#include "Game/KT1/Core/Economy/Settlement.h"
#include "Game/KT1/Core/EconomyRules/Cancel.h"
#include "Game/KT1/Core/HudKit/Amount.h"
#include "Game/KT1/Core/TimedRules/StunPulse.h"


using namespace KT1::Core;

namespace {
struct Scaled {   // the scale for one case, and the identity again after it
	explicit Scaled(const EcoScale& s) { SetEcoScale(s); }
	~Scaled() { SetEcoScale({}); }
};
}

KT1_CASE("ECOSCALE-IDENTITY", "without a file every amount stays as it is") {
	KT1_CHECK(Eco().Mass(10.0f) == 10.0f && Eco().Energy(0.001f) == 0.001f && Eco().MassOut(7.3f) == 7.3f && Eco().EnergyOut(7.3f) == 7.3f);
	KT1_CHECK(Economy::EnergyReturn{}.largeStore == 100000.0f && Economy::EnergyReturn{}.amount == 10000.0f);
}

KT1_CASE("ECOSCALE-REFUSE", "a factor of zero, below it or above one leaves both at one") {
	const Scaled s({0.0f, 0.05f});
	KT1_CHECK(Eco().mass == 1.0f && Eco().energy == 1.0f);   // both or none
	SetEcoScale({0.5f, -1.0f});
	KT1_CHECK(Eco().mass == 1.0f && Eco().energy == 1.0f);
	SetEcoScale({2.0f, 1.0f});
	KT1_CHECK(Eco().mass == 1.0f);
}

KT1_CASE("ECOSCALE-FIXED", "fixed amounts of the original follow the factors") {
	const Scaled s({0.5f, 0.0625f});
	KT1_CHECK(Economy::EnergyReturn{}.largeStore == 6250.0f && Economy::EnergyReturn{}.amount == 625.0f);
	KT1_CHECK(Eco().MassOut(Eco().Mass(36.0f)) == 36.0f && Eco().EnergyOut(Eco().Energy(36.0f)) == 36.0f);
}

KT1_CASE("ECOSCALE-READ", "one decimal at most, whole from 100, never 0 for something") {
	using HudKit::AmountText, HudKit::SignedAmount;
	KT1_CHECK(AmountText(0) == "0" && AmountText(-3) == "0" && AmountText(0.01f) == "&lt;0.1");
	KT1_CHECK(AmountText(0.5f) == "0.5" && AmountText(0.45f) == "0.5" && AmountText(0.449999f) == "0.5" && AmountText(0.44f) == "0.4");
	KT1_CHECK(AmountText(28) == "28" && AmountText(13.3f) == "13.3" && AmountText(13.04f) == "13" && AmountText(99.9f) == "99.9");
	KT1_CHECK(AmountText(99.97f) == "100" && AmountText(100.4f) == "100" && AmountText(100.5f) == "101");
	KT1_CHECK(AmountText(17500) == "17500" && AmountText(17500, true) == "17,500" && AmountText(1234567, true) == "1,234,567");
	KT1_CHECK(SignedAmount(0.5f) == "+0.5" && SignedAmount(-13.3f) == "-13.3" && SignedAmount(0.02f) == "0" && SignedAmount(-0.02f) == "0");
	KT1_CHECK(HudKit::NoAmount(0) && HudKit::NoAmount(-0.04f) && !HudKit::NoAmount(0.05f));
}

KT1_CASE("ECOSCALE-SHORT", "the short form starts where the data say") {
	EcoScale scale;
	scale.shortFrom = 10000.0f;
	const Scaled s(scale);
	using HudKit::AmountText;
	KT1_CHECK(AmountText(9999) == "9999" && AmountText(9999, true) == "9,999" && AmountText(10000) == "10k" && AmountText(17500, true) == "17.5k");
	KT1_CHECK(AmountText(999949) == "999.9k" && AmountText(999950) == "1M" && AmountText(1540000) == "1.5M");
}

KT1_CASE("ECOSCALE-RECLAIM", "reclaiming takes as long and gives the scaled amounts, whichever resource is the larger one") {
	using namespace BuildSteps;
	constexpr float M = 0.5f, E = 0.0625f;   // powers of two: exact
	for (const Amounts value: {Amounts{100, 40}, Amounts{40, 100}, Amounts{0, 250}, Amounts{36, 0}}) {
		SetEcoScale({});
		const Taken wreck = WreckStep(value, value, 25, 4, 1, 10), prop = PropStep(value, value, 5, 4, 0.5f, 10);
		const float unit = UnitReclaimStep(value.m, value.e, 10, 2, 1, 10).step;
		const Scaled s({M, E});
		const Amounts small{value.m * M, value.e * E};
		const Taken wreckSmall = WreckStep(small, small, 25, 4, 1, 10), propSmall = PropStep(small, small, 5, 4, 0.5f, 10);
		KT1_CHECK(wreckSmall.progress == wreck.progress && wreckSmall.gain.m == wreck.gain.m * M && wreckSmall.gain.e == wreck.gain.e * E && wreckSmall.gone == wreck.gone);
		KT1_CHECK(propSmall.progress == prop.progress && propSmall.gain.m == prop.gain.m * M && propSmall.gain.e == prop.gain.e * E && propSmall.gone == prop.gone);
		KT1_CHECK(UnitReclaimStep(small.m, small.e, 10, 2, 1, 10).step == unit);
	}
}
