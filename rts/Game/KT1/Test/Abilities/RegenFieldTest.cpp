#include <cmath>

#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Core/Abilities/RegenField.h"
#include "Game/KT1/Core/Veterancy/VetState.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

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

KT1_CASE("SP7-AURA-REACH", "regen aura: the satellite, the guided missile and the drones are of none of its categories") {
	KT1_CHECK(!AuraReaches(Is("T4-AIR-ORBIT")));
	KT1_CHECK(!AuraReaches(Is("T2-AIR-MSL", Race::Grey)));
	KT1_CHECK(!AuraReaches(Is("T2-AIR-DRONE")));
	KT1_CHECK(!AuraReaches(Is("T3-AIR-DRONE")));
	KT1_CHECK(!AuraReaches(Is("T0-AIR-DRONE", Race::None)));   // m1_drone
	KT1_CHECK(!AuraReaches(Is("T2-AIR-DRONE", Race::None)));   // spc_eng_drone
	KT1_CHECK(!AuraReaches(Is("T3-AIR-DRONE", Race::None)));   // m3_deputy_drone
	KT1_CHECK(AuraReaches(Is("T1-AIR-DRONE", Race::Arachnid)));
	KT1_CHECK(AuraReaches(Is("T2-AIR-DRONE", Race::Human, 2)));
	KT1_CHECK(AuraReaches(Is("T2-AIR-BOMB", Race::Grey)));
	KT1_CHECK(AuraReaches(Is("T4-AIR-GIANT", Race::Grey)));
	KT1_CHECK(AuraReaches({}));
}

KT1_CASE("13-010", "advanced regen aura: higher floor and ceilings") {
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 100.0f, Tech::T2), 15.0f);   // floor
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 2000.0f, Tech::T2), 50.0f);  // 70 capped at 50
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 2000.0f, Tech::T3), 70.0f);
	KT1_CHECK_EQ(RegenFromField(ADVANCED_REGEN_AURA, 10000.0f, Tech::SCU), 140.0f);
	// the floor is on base + aura: a unit that already heals 2/s needs only 1/s more to reach the basic floor of 3
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 50.0f, Tech::T1, 2.0f), 1.0f);
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 50.0f, Tech::T1, 5.0f), 1.0f);    // base alone is over the floor: the aura share (2% of 50) still adds
	KT1_CHECK_EQ(RegenFromField(REGEN_AURA, 400.0f, Tech::T1, 2.0f), 8.0f);   // above the floor: the aura share is unchanged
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

KT1_CASE("VET-DS56-AURA-COMPOSE", "a level-up scales the aura-raised max, the aura add scales with it, and the expiry leaves the level's max") {
	using KT1::Core::Veterancy::LevelMax;
	float added = 0, mx = 1000.0f;
	mx += AuraHealthDelta(mx, added, REGEN_AURA.healthMult);                 // 1100, added 100
	const float up = LevelMax(mx, 0, 1, 0.1f);                              // 1210, not 1100
	KT1_CHECK(std::fabs(up - 1210.0f) < 0.01f);
	added *= up / mx; mx = up;                                              // the Rules side: added 110
	KT1_CHECK(std::fabs(AuraHealthDelta(mx, added, REGEN_AURA.healthMult)) < 0.01f);   // a refresh adds nothing
	mx += AuraHealthDelta(mx, added, 1.0f);                                 // the aura ends
	KT1_CHECK(std::fabs(mx - 1100.0f) < 0.01f);
	KT1_CHECK(std::fabs(LevelMax(mx, 1, 2, 0.1f) - 1200.0f) < 0.01f);      // the next level, from the level-1 max
}

KT1_CASE("VET-7-UPGRADE-LEVEL", "an upgrade's health is scaled by the level and the aura, so the order of upgrade, level and aura does not matter") {
	using KT1::Core::Veterancy::LevelMax;
	const auto near = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
	float none = 0;
	const float first = LevelMax(1000.0f + UpgradeHealthDelta(500, 1, 1000, none), 0, 2, 0.1f);   // upgrade, then two levels
	const float leveled = LevelMax(1000.0f, 0, 2, 0.1f);                                          // two levels, then the upgrade
	const float second = leveled + UpgradeHealthDelta(500, 1.2f, leveled, none);
	KT1_CHECK(near(first, 1800.0f) && near(second, 1800.0f));   // (1000 + 500) x 1.2, not 1700
	KT1_CHECK_EQ(none, 0.0f);
	float added = 0, mx = leveled;
	mx += AuraHealthDelta(mx, added, REGEN_AURA.healthMult);                 // 1320, added 120
	mx += UpgradeHealthDelta(500, 1.2f, mx, added);
	KT1_CHECK(near(mx, 1980.0f) && near(added, 180.0f));                    // (1000 + 500) x 1.2 x 1.1
	KT1_CHECK(near(AuraHealthDelta(mx, added, REGEN_AURA.healthMult), 0));  // a refresh adds nothing
	mx += UpgradeHealthDelta(-500, 1.2f, mx, added);                        // the upgrade is removed
	KT1_CHECK(near(mx, 1320.0f) && near(added, 120.0f));
	mx += AuraHealthDelta(mx, added, 1.0f);                                 // the aura ends
	KT1_CHECK(near(mx, 1200.0f));
}

KT1_CASE("SHARE-2-AURA-CAPTURE", "a unit captured under an aura: the aura ends before the health is read, so the successor keeps only its level's and upgrades' max") {
	float added = 0, mx = 1650.0f;                                           // (1000 + 500) x 1.1
	mx += AuraHealthDelta(mx, added, ADVANCED_REGEN_AURA.healthMult);
	KT1_CHECK(std::fabs(mx - 1980.0f) < 0.01f);
	mx += AuraHealthDelta(mx, added, 1.0f);                                  // AbilitiesApi::EndAura at the capture
	KT1_CHECK(std::fabs(mx - 1650.0f) < 0.01f && std::fabs(added) < 0.01f);
	float fresh = 0;                                                         // the captor's own aura on the successor
	KT1_CHECK(std::fabs(mx + AuraHealthDelta(mx, fresh, REGEN_AURA.healthMult) - 1815.0f) < 0.01f);
}
