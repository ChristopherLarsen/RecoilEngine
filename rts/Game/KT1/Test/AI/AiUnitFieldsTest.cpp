/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/AI/AiUnitFields.h"
#include "Game/KT1/Test/KT1Test.h"
using namespace KT1::Core::AI::UnitFields;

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
