#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Core/Abilities/RegenField.h"

using namespace KT1::Core::Abilities;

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
