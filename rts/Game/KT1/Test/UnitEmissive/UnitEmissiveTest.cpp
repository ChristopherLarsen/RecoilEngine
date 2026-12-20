/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 unit emissive is added to the lit colour.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/UnitEmissive.h"

namespace {
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0001f; }
}

KT1_CASE("UEMIT-ADD", "emissive adds albedo * 2 * emissive on top of the lit colour") {
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.3f, 0.5f, 0.0f), 0.3f));
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.3f, 0.5f, 0.5f), 0.8f));
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.3f, 0.5f, 1.0f), 1.3f));
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.3f, 0.5f, 3.0f), 1.3f));
}

KT1_CASE("UEMIT-DARK", "an unlit glowing texel still glows; a black albedo adds nothing") {
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.0f, 0.4f, 1.0f), 0.8f));
	KT1_CHECK(Near(KT1::UnitEmissive::Add(0.2f, 0.0f, 1.0f), 0.2f));
}
