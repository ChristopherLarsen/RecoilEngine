/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/InMatchAsks.h"

using namespace KT1::Core::Front;

KT1_CASE("FRONT-INMATCH-ROUTE", "the five in-match front asks each go to a native call; every other ask stays as it was") {
	KT1_CHECK((InMatchAsk("groundshade") == InMatch::GroundShade));
	KT1_CHECK((InMatchAsk("shadowdistance") == InMatch::ShadowDistance));
	KT1_CHECK((InMatchAsk("action") == InMatch::Action));
	KT1_CHECK((InMatchAsk("resetkeys") == InMatch::ResetKeys));
	KT1_CHECK((InMatchAsk("restart") == InMatch::Restart));
	for (const char* other: {"option", "optionsdone", "save", "quit", "echo", "remember", "", "GroundShade", "action "})
		KT1_CHECK((InMatchAsk(other) == InMatch::None));
	KT1_CHECK((RESTART_SCRIPT == 3));
}

KT1_CASE("FRONT-INMATCH-SHADE", "the ground shade level is the asked number floored and held to 0 .. the top") {
	KT1_CHECK((ShadeLevelOf(0, 2) == 0 && ShadeLevelOf(1, 2) == 1 && ShadeLevelOf(2, 2) == 2));
	KT1_CHECK((ShadeLevelOf(1.9, 2) == 1 && ShadeLevelOf(0.5, 2) == 0));
	KT1_CHECK((ShadeLevelOf(-1, 2) == 0 && ShadeLevelOf(7, 2) == 2));
	KT1_CHECK((ShadeLevelOf(NAN, 2) == 0 && ShadeLevelOf(INFINITY, 2) == 2 && ShadeLevelOf(-INFINITY, 2) == 0));
}
