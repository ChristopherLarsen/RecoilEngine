/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/FactoryWork.h, engine-free: one job at a time during an upgrade, capture keeps the half-built unit.

#include "../KT1Test.h"

#include "Game/KT1/Core/Orders/FactoryWork.h"

using namespace KT1::Core::Orders;

KT1_CASE("FAC-PROD-UPGRADE-HOLD", "a half-built unit gets no build power while its factory upgrades") {
	KT1_CHECK(FeedsBuildee(false));
	KT1_CHECK(!FeedsBuildee(true));
}

KT1_CASE("FAC-PROD-CAPTURE", "an enemy capture keeps one build of the half-built unit, paused; the rest is lost") {
	const CaptureCarry a = OnFactoryCapture(true, true, false);
	KT1_CHECK(a.rebuild && a.pause);
	const CaptureCarry b = OnFactoryCapture(true, false, false);
	KT1_CHECK(!b.rebuild && !b.pause);                     // nothing under way
	const CaptureCarry c = OnFactoryCapture(true, true, true);
	KT1_CHECK(!c.rebuild);                                 // mid-upgrade: nothing carries
	const CaptureCarry d = OnFactoryCapture(false, true, false);
	KT1_CHECK(!d.rebuild && !d.pause);                     // ally gift: the engine keeps it all
	KT1_CHECK(TakesCarry(0.4f, 7, 7));
	KT1_CHECK(!TakesCarry(0.4f, 7, 8));                    // another product, or the same one ordered anew
	KT1_CHECK(!TakesCarry(0.0f, 7, 7));                    // given once
	KT1_CHECK(CarriedHealth(10, 1000, 0.4f) == 400);
	KT1_CHECK(CarriedHealth(500, 1000, 0.4f) == 500);
	KT1_CHECK(CarriedHealth(0, 1000, 2.0f) == 1000);
}
