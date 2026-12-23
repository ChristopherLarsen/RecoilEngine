/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: where a gun's range is measured, and how much of it counts (RangeGate.h).

#include "Game/KT1/Core/Targeting/RangeGate.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
constexpr float MU = 8.0f;
}

KT1_CASE("TGT-RANGE-FULL", "a target counts up to the full range itself and not beyond") {
	const float range = 14 * MU;                                        // T1-LAND-BOT-A
	KT1_CHECK(InPlaneRange(100, 100, 100, 100 + 0.95f * range, range));
	KT1_CHECK(InPlaneRange(100, 100, 100, 100 + range, range));          // the edge is inside
	KT1_CHECK(!InPlaneRange(100, 100, 100, 100 + range + 0.1f, range));
	KT1_CHECK(!InPlaneRange(100, 100, 100 + 0.8f * range, 100 + 0.8f * range, range));   // both axes count
}

KT1_CASE("TGT-RANGE-LASER", "a laser with the original's range check keeps its full range; the stock one is rounded down") {
	const float range = 22 * MU, step = 30 * MU / 30;                    // 8 elmos a step: a whole number of steps
	KT1_CHECK_EQ(LaserRange(range, step, false), range);
	const float fast = 90 * MU / 30;                                     // 24 elmos a step
	KT1_CHECK_EQ(LaserRange(range, fast, false), 168.0f);
	KT1_CHECK_EQ(LaserRange(range, fast, true), range);
	KT1_CHECK_EQ(LaserRange(5.0f, fast, false), fast);                   // never under one step
}

KT1_CASE("TGT-RANGE-BEAM", "a beam from a turret behind the unit's centre still reaches a target at full range") {
	const float range = 60 * MU, behind = 24.0f;
	const float reach = BeamReach(range, 0, 0, 0, -behind, true);
	KT1_CHECK(InPlaneRange(0, 0, 0, range, range) && InPlaneRange(0, -behind, 0, range, reach));
	KT1_CHECK_EQ(BeamReach(range, 0, 0, 0, -behind, false), range);
}
