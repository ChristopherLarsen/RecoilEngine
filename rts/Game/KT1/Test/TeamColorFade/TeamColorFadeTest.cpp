/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 team colour fade-in during construction.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/TeamColorFade.h"

namespace {
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0001f; }
}

KT1_CASE("TCFADE-RAMP", "no team colour below 90% built, then a linear ramp to full") {
	KT1_CHECK_EQ(KT1::TeamColorFade::Factor(1.0f), 0.0f);
	KT1_CHECK_EQ(KT1::TeamColorFade::Factor(0.5f), 0.0f);
	KT1_CHECK_EQ(KT1::TeamColorFade::Factor(0.1f), 0.0f);
	KT1_CHECK(Near(KT1::TeamColorFade::Factor(0.05f), 0.5f));
	KT1_CHECK(Near(KT1::TeamColorFade::Factor(0.01f), 0.9f));
}

KT1_CASE("TCFADE-DONE", "a finished unit keeps full team colour") {
	KT1_CHECK_EQ(KT1::TeamColorFade::Factor(0.0f), 1.0f);
	KT1_CHECK_EQ(KT1::TeamColorFade::Factor(-1.0f), 1.0f);
}
