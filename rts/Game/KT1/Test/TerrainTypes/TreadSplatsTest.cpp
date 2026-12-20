/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 tread splat cases (tread-splats): the original's interval in ticks, the schedule, and the oriented quad.

#include "Game/KT1/Core/TerrainTypes/TreadSplats.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

namespace {
using namespace KT1::Core::TerrainTypes;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
} // namespace

KT1_CASE("TT-TREADSPLAT-INTERVAL", "the interval counts whole original ticks, at least one") {
	KT1_CHECK(SplatIntervalFrames(0.2f) == 6);   // UEL0201: 2 ticks
	KT1_CHECK(SplatIntervalFrames(0.1f) == 3);   // the default
	KT1_CHECK(SplatIntervalFrames(0.0f) == 3);   // max(1, 0) ticks
	KT1_CHECK(SplatIntervalFrames(0.04f) == 3);
	KT1_CHECK(SplatIntervalFrames(0.5f) == 15);
}

KT1_CASE("TT-TREADSPLAT-DUE", "a splat on the first moving frame, then one every interval") {
	KT1_CHECK(SplatDue(-1, 100, 6));
	KT1_CHECK(!SplatDue(100, 105, 6));
	KT1_CHECK(SplatDue(100, 106, 6));
}

KT1_CASE("TT-TREADSPLAT-QUAD", "size x across the unit, size z along it") {
	SplatV2 c[4];
	SplatCorners({10.0f, 20.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, 4.0f, 2.0f, c);
	KT1_CHECK(Near(c[0].x, 8.0f) && Near(c[0].z, 21.0f));
	KT1_CHECK(Near(c[1].x, 12.0f) && Near(c[1].z, 21.0f));
	KT1_CHECK(Near(c[2].x, 12.0f) && Near(c[2].z, 19.0f));
	KT1_CHECK(Near(c[3].x, 8.0f) && Near(c[3].z, 19.0f));
}
