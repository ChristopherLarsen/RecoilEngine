/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 units under water darken with depth and take on the water's colour.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/UnderwaterTint.h"

namespace {
namespace UT = KT1::UnderwaterTint;
bool Near(float a, float b) { return std::fabs(a - b) <= 0.0005f; }
}

KT1_CASE("UWTINT-SURFACE", "at the surface nothing changes: the lit colour and the emitted light") {
	KT1_CHECK(Near(UT::Shade(0.5f, 0.0f, 0.0f, 1.0f, 0.3f, 0.1f), 0.5f));
	KT1_CHECK(Near(UT::Shade(0.5f, 0.4f, 0.0f, 0.2f, 0.3f, 0.1f), 0.9f));
}

KT1_CASE("UWTINT-CURVE", "exp(-2 s) down and exp(-s / cosV) up, s = depth over the abyss; the whole abyss is the most") {
	const UT::Light half = UT::Left(UT::ABYSS_ELMOS * 0.5f, 1.0f);
	KT1_CHECK(Near(half.in, 0.36788f));
	KT1_CHECK(Near(half.out, 0.60653f));
	const UT::Light slant = UT::Left(UT::ABYSS_ELMOS * 0.5f, 0.5f);   // twice the way back at 30 degrees over the water
	KT1_CHECK(Near(slant.in, half.in));
	KT1_CHECK(Near(slant.out, 0.36788f));
	const UT::Light deep = UT::Left(UT::ABYSS_ELMOS * 9.0f, 1.0f);
	KT1_CHECK(Near(deep.in, 0.13534f));
	KT1_CHECK(Near(deep.out, 0.36788f));
}

KT1_CASE("UWTINT-LEVEL", "a camera level with the unit or below it sees the water's colour, never a broken number") {
	for (const float cosV : {0.0f, -1.0f}) KT1_CHECK(Near(UT::Shade(1.0f, 1.0f, 60.0f, cosV, 0.3f, 0.1f), 0.1f * UT::FLOOR_SHADE));
}

KT1_CASE("UWTINT-EMISSION", "emitted light is weakened on the way up alone") {
	const float dark = UT::Shade(0.0f, 0.0f, 60.0f, 1.0f, 0.3f, 0.1f);
	const float lit = UT::Shade(0.5f, 0.0f, 60.0f, 1.0f, 0.3f, 0.1f) - dark;
	const float glow = UT::Shade(0.0f, 0.5f, 60.0f, 1.0f, 0.3f, 0.1f) - dark;
	KT1_CHECK(lit > 0.0f);
	KT1_CHECK(Near(lit / glow, 0.36788f));
}
