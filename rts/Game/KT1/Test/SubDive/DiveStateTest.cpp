/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/SubDive/DiveState.h, engine-free (recheck 03-071/081/084).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/SubDive/DiveState.h"

using namespace KT1::Core::SubDive;

namespace {
	bool Near(float a, float b) { return std::fabs(a - b) <= 0.001f; }
	constexpr float CLEAR = 0.26f;   // PARITY: the 0.25 floor clearance of the original, as our default (DESIGN rounding)
}

KT1_CASE("SUBDIVE-AVAIL", "the depth a dive can reach is the water above floor + clearance, never below 0") {
	KT1_CHECK(Near(AvailableDepth(-10.0f, CLEAR), 9.74f));
	KT1_CHECK(Near(AvailableDepth(-0.1f, CLEAR), 0.0f));
	KT1_CHECK(Near(AvailableDepth(5.0f, CLEAR), 0.0f));
}

KT1_CASE("SUBDIVE-SHALLOW-END", "a dive over a shallow floor ends once the depth reaches the floor's limit; a deep floor waits for the target") {
	// target 5 elmos (DESIGN: test value), floor at -3: the limit is 2.74
	KT1_CHECK(!FloorEndsDive(true, 1.0f, 5.0f, -3.0f, CLEAR));
	KT1_CHECK(FloorEndsDive(true, 2.74f, 5.0f, -3.0f, CLEAR));
	KT1_CHECK(FloorEndsDive(true, 3.5f, 5.0f, -3.0f, CLEAR));
	// floor at -20: deeper than the target, never ended early
	KT1_CHECK(!FloorEndsDive(true, 4.9f, 5.0f, -20.0f, CLEAR));
}

KT1_CASE("SUBDIVE-SURFACE-NOT-ENDED", "surfacing is never ended by the floor; a zero target is never ended early") {
	KT1_CHECK(!FloorEndsDive(false, 2.0f, 0.0f, -1.0f, CLEAR));
	KT1_CHECK(!FloorEndsDive(true, 0.0f, 0.0f, -1.0f, CLEAR));
}
