/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Input/ScreenPick.h"

using KT1::Core::Input::FeatureTakesUnitPick;

KT1_CASE("INPUT-DS55-UNIT-OVER-FEATURE", "past zoom 150 a nearer feature leaves the unit picked; feature-only pixels still pick it") {
	KT1_CHECK(!FeatureTakesUnitPick(true, 400.0f, true));    // a tree in front of a tank, model zoom: the tank
	KT1_CHECK(!FeatureTakesUnitPick(true, 151.0f, true));
	KT1_CHECK(FeatureTakesUnitPick(true, 150.0f, true));     // close zoom: the nearer prop as before
	KT1_CHECK(!FeatureTakesUnitPick(true, 100.0f, false));   // close zoom, the unit nearer: the unit
	KT1_CHECK(FeatureTakesUnitPick(false, 400.0f, false));   // no unit: the feature (reclaim)
}
