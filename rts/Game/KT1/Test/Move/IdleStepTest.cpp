/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/IdleStep.h"

KT1_CASE("MOVE-IDLE-STEP", "a standing unit's pre-collision step is left out only when nothing at all waits for it") {
	using namespace KT1::Core::Move;
	PreStepFacts rest;
	rest.idle = rest.quiet = rest.waypointsSynced = rest.pathStepEmpty = true;
	KT1_CHECK(PreStepChangesNothing(rest));
	KT1_CHECK(!PreStepChangesNothing(PreStepFacts{}));
	const auto Without = [&](auto change) { PreStepFacts f = rest; change(f); return !PreStepChangesNothing(f); };
	KT1_CHECK(Without([](PreStepFacts& f) { f.idle = false; }));              // an order, damage, building, carried
	KT1_CHECK(Without([](PreStepFacts& f) { f.quiet = false; }));             // a push, a path, an arrival
	KT1_CHECK(Without([](PreStepFacts& f) { f.waypointsSynced = false; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.pathStepEmpty = false; }));     // the heat map of the other path finder
	KT1_CHECK(Without([](PreStepFacts& f) { f.falling = true; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.onSlope = true; }));            // the ground under it became too steep
	KT1_CHECK(Without([](PreStepFacts& f) { f.movingBit = true; }));          // the step that ends its move still runs
	KT1_CHECK(Without([](PreStepFacts& f) { f.reversing = true; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.oldSpeed = 0.5f; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.newSpeed = 0.5f; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.currentSpeed = 0.5f; }));
	KT1_CHECK(Without([](PreStepFacts& f) { f.deltaSpeed = -0.0f; }));        // the step writes plus zero
}

KT1_CASE("MOVE-IDLE-REACH", "a step that can change another unit is told from one that cannot") {
	using namespace KT1::Core::Move;
	KT1_CHECK(!PreStepReachesOthers(false, false, false, false, 0.0f, 0.0f));
	KT1_CHECK(!PreStepReachesOthers(false, false, false, false, 1.0f, -1.2f));   // driving on
	KT1_CHECK(PreStepReachesOthers(true, false, false, false, 0.0f, 0.0f));
	KT1_CHECK(PreStepReachesOthers(false, true, false, false, 0.0f, 0.0f));
	KT1_CHECK(PreStepReachesOthers(false, false, true, false, 0.0f, 0.0f));
	KT1_CHECK(PreStepReachesOthers(false, false, false, true, 0.0f, 0.0f));
	KT1_CHECK(PreStepReachesOthers(false, false, false, false, 0.0f, 1.0f));     // its script is told that it starts
	KT1_CHECK(PreStepReachesOthers(false, false, false, false, -1.0f, 0.0f));
}
