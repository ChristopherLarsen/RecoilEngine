/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 beam visibility cases (07-006): a beam draws when either its start or its far end is in the viewer's sight.

#include "Game/KT1/Core/ShotFollower/ShotFollowerCore.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::ShotFollower;

KT1_CASE("BEAMVIS-FAR-END", "07-006: an enemy beam draws when the far end alone is seen, and when the start alone is seen") {
	KT1_CHECK(BeamVisible(true, false, true, false));    // far end only
	KT1_CHECK(BeamVisible(true, true, false, false));    // start only
	KT1_CHECK(BeamVisible(true, true, true, false));     // both ends
}

KT1_CASE("BEAMVIS-NEITHER", "07-006: an enemy beam with neither end seen is hidden; a friendly beam draws unseen") {
	KT1_CHECK(!BeamVisible(true, false, false, false));  // enemy, neither end
	KT1_CHECK(BeamVisible(false, false, false, false));  // friendly, neither end
}

KT1_CASE("BEAMVIS-BYPASS", "07-006: a full-view spectator sees an enemy beam with neither end seen") {
	KT1_CHECK(BeamVisible(true, false, false, true));
}
