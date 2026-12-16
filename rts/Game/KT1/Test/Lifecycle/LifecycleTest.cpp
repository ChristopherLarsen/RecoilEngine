/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Lifecycle;

KT1_CASE("LIFE-FAMILY", "02-069 #6: a code is of a family when it is it or continues it with '-'") {
	KT1_CHECK(OfFamily("T1-PD", {"T1-PD"}) && OfFamily("T1-PD-X", {"T2-ABM", "T1-PD"}));
	KT1_CHECK(!OfFamily("T1-PDX", {"T1-PD"}) && !OfFamily("T1", {"T1-PD"}) && !OfFamily("T1-PD", {}));
}

KT1_CASE("LIFE-VALUE", "02-069 #6: name:number entries, by family; 0 when not listed") {
	KT1_CHECK(ValueOf("T2-ABM-B", {"T1-PD:2", "T2-ABM:3.5"}) == 3.5f);
	KT1_CHECK(ValueOf("T3-X", {"T1-PD:2", "bad"}) == 0.0f);
}

KT1_RATE_CASE("LIFE-ACTIVATION", "02-116 lock only the two activating walkers for their animation durations") {
	const auto values = ActivationTimes();
	const int sps = testCase.StepsPerSecond();
	KT1_CHECK(KT1::Core::Rate::Every(ValueOf("T4-LAND-MEGA-X", values)) == (sps == 30 ? 130 : 43));
	KT1_CHECK(KT1::Core::Rate::Every(ValueOf("T4-LAND-MEGA-C-X", values)) == 5 * sps);
	KT1_CHECK(ValueOf("T4-LAND-MEGA-B-X", values) == 0 && ValueOf("T4-LAND-MEGA-Y", values) == 0);
}

KT1_CASE("LIFE-SNAP", "02-069 #3/#6: headings snap to whole steps from the start, flooring halves") {
	KT1_CHECK(SnapHeading(0, 1000, 0) == 1000);
	KT1_CHECK(SnapHeading(0, 16000, 16384) == 16384 && SnapHeading(0, 8000, 16384) == 0);
	KT1_CHECK(SnapHeading(0, -8193, 16384) == -16384 && SnapHeading(0, -8192, 16384) == 0 && SnapHeading(0, 8192, 16384) == 16384);
	KT1_CHECK(SnapHeading(100, 100 + 40000, 32768) == static_cast<short>(100 + 32768));
}

KT1_CASE("LIFE-WRECK", "02-070 #3: rebuilt only after a death that leaves a wreck") {
	KT1_CHECK(LeavesWreck(true, -50.0f, 100.0f, 1.0f) && LeavesWreck(true, -100.0f, 100.0f, 1.0f) && LeavesWreck(true, 0.0f, 100.0f, 1.0f));
	KT1_CHECK(!LeavesWreck(true, -101.0f, 100.0f, 1.0f) && !LeavesWreck(false, -1.0f, 100.0f, 1.0f) && !LeavesWreck(true, -1.0f, 0.0f, 1.0f));
}
