/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 world drag interior. The stock rectangle keeps ownership of the threshold.
#include "Game/KT1/Core/HudSelect/SelectionFill.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::HudSelect::FillAlpha;

KT1_CASE("HUD-SELECT-BOX-FILL", "only an unarmed selection press with a visible outline can tint the interior") {
	KT1_CHECK_EQ(FillAlpha(0.8f, false, false), 0.0f);
	KT1_CHECK_EQ(FillAlpha(0.8f, true, true), 0.0f);
	KT1_CHECK_EQ(FillAlpha(0.0f, true, false), 0.0f);
	const float gold = FillAlpha(0.8f, true, false);
	KT1_CHECK(gold > 0.079f && gold < 0.081f);
	KT1_CHECK_EQ(FillAlpha(0.4f, true, false), gold * 0.5f);
	KT1_CHECK_EQ(FillAlpha(2.0f, true, false), 0.1f);
}
