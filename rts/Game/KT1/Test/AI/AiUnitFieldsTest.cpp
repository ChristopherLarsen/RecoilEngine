/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/AI/AiUnitFields.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;
using namespace KT1::Core::AI::UnitFields;

KT1_CASE("AI-FIELD-READ", "14-001 absent, explicit and invalid definition modes remain distinct") {
	const auto defaults = Read("", "", 0, true);
	KT1_CHECK(defaults.startMode == StartMode::Default && !defaults.hasSurfaceOverride);
	const auto sub = Read("fire_at_will", "1", -60, true);
	KT1_CHECK(sub.startMode == StartMode::FireAtWill && sub.hasSurfaceOverride && sub.surfaceToAttack);
	KT1_CHECK_EQ(ApproachAngle(sub), 60);
	KT1_CHECK(!Read("ground", "1", 0, false).hasSurfaceOverride);
	KT1_CHECK(!Read("hold", "unknown", 0, true).hasSurfaceOverride);
	KT1_CHECK(Read("unknown", "0", 0, true).startMode == StartMode::Default);
}

KT1_CASE("AI-FIELD-UNIT", "14-001: defaults change nothing; surfacing and the attack angle follow the fields") {
	Fields f;
	KT1_CHECK(f.startMode == StartMode::Default);
	KT1_CHECK(!ShouldSurface(f, true, true));
	f.surfaceToAttack = true;
	KT1_CHECK(ShouldSurface(f, true, true));
	KT1_CHECK(!ShouldSurface(f, false, true));
	f.attackAngle = -30; KT1_CHECK_EQ(ApproachAngle(f), 30);
	f.attackAngle = 120; KT1_CHECK_EQ(ApproachAngle(f), 90);
}

KT1_CASE("AI-FIELD-FLEET-DIVE", "MOV-011 v5: submersibles go down with their group, but not the Aeon experimental battleship") {
	KT1_CHECK(DivesInFleet(Is("T1-NAV-SUB", Race::Arachnid), true) && DivesInFleet(Is("T2-NAV-DEST", Race::Hadean), true) && DivesInFleet(Is("T4-NAV-GIANT", Race::Grey), true));
	KT1_CHECK(!DivesInFleet(Is("T4-NAV-GIANT"), true));
	KT1_CHECK(!DivesInFleet(Is("T2-NAV-DEST", Race::Arachnid), false));
}
