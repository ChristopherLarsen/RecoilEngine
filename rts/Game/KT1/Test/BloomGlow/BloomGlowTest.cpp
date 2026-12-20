/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 bloom glow mask (TCB-05): what a model writes into the frame alpha and the weight the bloom gives it.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/BloomGlow.h"

namespace {
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0001f; }
}

KT1_CASE("BLOOMGLOW-NONE", "a cleared alpha and a model with no emissive do not bloom") {
	KT1_CHECK_EQ(KT1::BloomGlow::Mask(0.0f), 0.0f);
	KT1_CHECK_EQ(KT1::BloomGlow::Mask(KT1::BloomGlow::ModelGlow(0.0f)), 0.0f);
	KT1_CHECK(Near(KT1::BloomGlow::ModelGlow(0.0f), 0.01f));
}

KT1_CASE("BLOOMGLOW-RAMP", "the original's glow copy: (alpha - 0.02) * 2, saturated") {
	KT1_CHECK(Near(KT1::BloomGlow::Mask(0.27f), 0.5f));
	KT1_CHECK(Near(KT1::BloomGlow::Mask(0.52f), 1.0f));
	KT1_CHECK_EQ(KT1::BloomGlow::Mask(1.0f), 1.0f);
	KT1_CHECK(Near(KT1::BloomGlow::ModelGlow(0.25f), 0.26f));
	KT1_CHECK(Near(KT1::BloomGlow::ModelGlow(2.0f), 1.0f));
	KT1_CHECK(Near(KT1::BloomGlow::Mask(KT1::BloomGlow::ModelGlow(0.25f)), 0.48f));
}

KT1_CASE("BLOOMGLOW-FACTION", "team colour glows on Seraphim and Aeon, Cybran glow is capped, UEF keeps its emissive") {
	using namespace KT1::BloomGlow;
	KT1_CHECK(Near(FactionGlow(1, 0.5f, 1.0f, 0.2f), 0.5f));
	KT1_CHECK(Near(FactionGlow(4, 0.0f, 1.0f, 0.5f), 0.03f));
	KT1_CHECK(Near(FactionGlow(4, 0.0f, 0.0f, 0.5f), 0.0f));
	KT1_CHECK(Near(FactionGlow(3, 0.1f, 1.0f, 0.9f), 0.23f));
	KT1_CHECK(Near(FactionGlow(2, 0.8f, 1.0f, 0.5f), 0.3f));
	KT1_CHECK(Near(FactionGlow(2, 0.1f, 1.0f, 0.5f), 0.1f));
	KT1_CHECK(Mask(ModelGlow(FactionGlow(3, 0.0f, 1.0f, 0.5f))) > 0.0f);     // Aeon team colour now blooms
}
