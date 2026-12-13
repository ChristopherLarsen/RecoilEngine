/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move LayerTransition: the timed land/water transition (03-070, 03-075).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/LayerTransition.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-LAYERTRANS", "flip point shifted by the offset; share runs 0..1 over the frames; no frames = done at once") {
	KT1_CHECK(LayerTransition::Wet(-0.5f, 0.0f));
	KT1_CHECK(!LayerTransition::Wet(-0.5f, -1.0f));
	KT1_CHECK(LayerTransition::Wet(-1.5f, -1.0f));
	KT1_CHECK_EQ(LayerTransition::Share(0, 40), 0.0f);
	KT1_CHECK_EQ(LayerTransition::Share(10, 40), 0.25f);
	KT1_CHECK_EQ(LayerTransition::Share(40, 40), 1.0f);
	KT1_CHECK_EQ(LayerTransition::Share(5, 0), 1.0f);
	KT1_CHECK_EQ(LayerTransition::Blend(2.0f, -2.0f, 0.25f), 1.0f);
}
