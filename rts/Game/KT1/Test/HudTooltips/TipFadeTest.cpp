/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/HudTooltips/Place.h"

namespace T = KT1::Core::HudTooltips;

KT1_CASE("TIPFADE-01", "the tip fades in over 0.25 s at dt*4") {
	float a = 0.0f;
	a = T::FadeIn(a, 0.1f);
	KT1_CHECK(a > 0.399f && a < 0.401f);
	a = T::FadeIn(a, 0.1f);
	KT1_CHECK(a > 0.799f && a < 0.801f);
	a = T::FadeIn(a, 0.1f);
	KT1_CHECK_EQ(a, 1.0f);
	KT1_CHECK_EQ(T::FadeIn(0.0f, 0.25f), 1.0f);
}

KT1_CASE("TIPFADE-02", "alpha clamps and ignores negative dt") {
	KT1_CHECK_EQ(T::FadeIn(1.0f, 5.0f), 1.0f);
	KT1_CHECK_EQ(T::FadeIn(0.5f, -1.0f), 0.5f);
	KT1_CHECK_EQ(T::FadeIn(-1.0f, 0.0f), 0.0f);
}
