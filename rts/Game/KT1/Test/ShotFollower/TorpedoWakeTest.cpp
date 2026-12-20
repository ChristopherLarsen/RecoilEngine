/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/ShotFollower/TorpedoWake.h"

#include <initializer_list>

using KT1::Core::ShotFollower::TorpedoBubbleScale;

KT1_CASE("SHOTF-TORPEDO-WAKE", "torpedo bubbles stay small from spawn through expansion and stock FX keep their size") {
	KT1_CHECK(TorpedoBubbleScale(false) == 1.0f);
	const float scale = TorpedoBubbleScale(true);
	// Stock radius bounds, including a full 70 steps of growth at 30 Hz.
	for (float radius : {1.0f, 2.0f, 3.0f}) {
		const float start = radius * scale;
		const float end = start + 70.0f * (0.01f * scale);
		KT1_CHECK(start > 0.0f && end > start);
		KT1_CHECK(2.0f * start * 11.0f >= 1.0f);
		KT1_CHECK(2.0f * end * 11.0f < 5.2f);
	}
}
