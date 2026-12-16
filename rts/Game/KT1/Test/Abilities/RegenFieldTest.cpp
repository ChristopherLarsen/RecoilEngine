#include <cmath>

#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Core/Abilities/RegenField.h"

using namespace KT1::Core::Abilities;

KT1_RATE_CASE("13-049-PULSE", "map-unit radii and per-owner pulses with five seconds of healing at both sim rates") {
	const int rate = testCase.StepsPerSecond();
	KT1::Core::Rate::SetStepsPerSecond(rate);
	KT1_CHECK_EQ(AuraRadius(REGEN_AURA, 8), 240.0f);
	KT1_CHECK_EQ(AuraRadius(ADVANCED_REGEN_AURA, 8), 280.0f);
	const int installed = 23, next = installed + PulseInterval();
	KT1_CHECK_EQ(next - installed, 51 * rate / 10);
	KT1_CHECK_EQ(AuraDuration(), 5 * rate);
	KT1_CHECK(AuraDue(installed, next, 0, 1));
	KT1_CHECK(!AuraDue(next - 1, next, 1, 1));
	KT1_CHECK(AuraDue(next, next, 1, 1));
	KT1_CHECK(AuraDue(installed + 1, next, 1, 2));
	KT1_CHECK(!AuraDue(next, next, 1, 0));
	KT1_CHECK(AuraAccepted(installed, next, true));
	KT1_CHECK(!AuraAccepted(next - 1, next, false));
	KT1_CHECK(AuraAccepted(next, next, false));
}

KT1_CASE("13-049", "regen aura: fraction of max health between floor and tech ceiling") {
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 400.0f, Tech::T1), 8.0f);    // 2% of 400
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 50.0f, Tech::T1), 3.0f);     // floor
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 5000.0f, Tech::T1), 10.0f);  // T1 ceiling
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 5000.0f, Tech::T3), 25.0f);
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 50000.0f, Tech::T4), 40.0f);
}

KT1_CASE("13-010", "advanced regen aura: higher floor and ceilings") {
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 100.0f, Tech::T2), 15.0f);   // floor
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 2000.0f, Tech::T2), 50.0f);  // 70 capped at 50
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 2000.0f, Tech::T3), 70.0f);
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 10000.0f, Tech::SCU), 140.0f);
}

KT1_CASE("13-049-B", "regen aura buff: max health by the multiplier on its base, replaced not stacked, removed whole") {
	float added = 0;
	KT1_CHECK(std::fabs((AuraHealthDelta(1000.0f, added, REGEN_AURA.healthMult)) - (100.0f)) < 0.01f);
	KT1_CHECK(std::fabs((added) - (100.0f)) < 0.01f);
	KT1_CHECK(std::fabs((AuraHealthDelta(1100.0f, added, REGEN_AURA.healthMult)) - (0.0f)) < 0.01f);           // refreshed: no stacking
	KT1_CHECK(std::fabs((AuraHealthDelta(1100.0f, added, ADVANCED_REGEN_AURA.healthMult)) - (100.0f)) < 0.01f);  // replaced by the advanced
	KT1_CHECK(std::fabs((AuraHealthDelta(1200.0f, added, 1.0f)) - (-200.0f)) < 0.01f);                          // ended
	KT1_CHECK(std::fabs((added) - (0.0f)) < 0.01f);
}

KT1_CASE("13-049-C", "regen aura: heal per frame capped at max health; tech from tier") {
	KT1_CHECK_EQ(AuraHealed(500.0f, 1000.0f, 10.0f, 10.0f), 501.0f);
	KT1_CHECK_EQ(AuraHealed(999.5f, 1000.0f, 10.0f, 10.0f), 1000.0f);
	KT1_CHECK_EQ(AuraHealed(1000.0f, 1000.0f, 10.0f, 10.0f), 1000.0f);
	KT1_CHECK(TechOfTier(1, false) == Tech::T1);
	KT1_CHECK(TechOfTier(3, false) == Tech::T3);
	KT1_CHECK(TechOfTier(4, false) == Tech::T4);
	KT1_CHECK(TechOfTier(2, true) == Tech::SCU);
	KT1_CHECK_EQ(AURA_PERIOD_FRAMES, 51);
}
