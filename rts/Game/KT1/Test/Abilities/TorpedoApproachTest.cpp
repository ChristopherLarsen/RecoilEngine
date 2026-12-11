/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (11-130): the layer approach range, elmos (1 mu = 8 elmos, as gun_range).

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

State Set() {
	State s;
	s.names = {"COOLING", "TORP"};
	s.sets.resize(1);
	Upgrade cooling, torp;
	cooling.name = 1; cooling.slot = 0; cooling.rangeUp = 30.5f * 8.0f;   // the cooling upgrade's gun reach, mu to elmos
	torp.name = 2; torp.slot = 1;
	s.sets[0] = {{1, cooling}, {2, torp}};
	s.values.roles[GUN] = 1;
	s.values.roles[TORP] = 2;
	s.values.gunRange = 22.5f * 8.0f;
	s.values.shotRange = 22.5f * 8.0f;
	s.values.torpedoRange = 60.5f * 8.0f;   // 484 elmos
	return s;
}
}

KT1_CASE("ABILITIES-TORP-LAND", "on land a fitted torpedo does not change the gun approach (11-130)") {
	const State s = Set();
	Upgraded u;
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK(EffectsOf(s, u).torpedo && EffectsOf(s, u).torpedoRange == 484.0f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), false), 180.0f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), false) / 8.0f, 22.5f);
}

KT1_CASE("ABILITIES-TORP-SUBMERGED", "submerged the torpedo's reach governs; without it fitted, the guns' (11-130)") {
	const State s = Set();
	Upgraded u;
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true), 484.0f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true) / 8.0f, 60.5f);
	s.Empty(u, *s.Find(u, 2));
	KT1_CHECK(!EffectsOf(s, u).torpedo);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true), 180.0f);
}

KT1_CASE("ABILITIES-TORP-COOLING", "cooling raises the land and fallback approach, never the torpedo's; emptying the tube falls back (11-130)") {
	const State s = Set();
	Upgraded u;
	s.Install(u, *s.Find(u, 1));
	s.Install(u, *s.Find(u, 2));
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), false), 244.0f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), false) / 8.0f, 30.5f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true), 484.0f);
	s.Empty(u, *s.Find(u, 2));
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true), 244.0f);
	KT1_CHECK_EQ(ApproachRange(EffectsOf(s, u), true) / 8.0f, 30.5f);
}
