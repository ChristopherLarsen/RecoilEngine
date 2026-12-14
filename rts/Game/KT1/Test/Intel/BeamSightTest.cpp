/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 07-006: beam visibility by sight of the beam's far end (Core/Intel/BeamSight.h).

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/BeamSight.h"

using KT1::Core::Intel::ShotSeen;

KT1_CASE("BEAM-SIGHT-FAR-END", "a beam is seen exactly when its far end is in sight, whatever its start") {
	KT1_CHECK(ShotSeen(true, false, true));    // fired from the fog into sight: drawn
	KT1_CHECK(!ShotSeen(true, true, false));   // fired from sight into the fog: not drawn
	KT1_CHECK(ShotSeen(true, true, true));
	KT1_CHECK(!ShotSeen(true, false, false));
}

KT1_CASE("BEAM-SIGHT-SHELLS-UNCHANGED", "a projectile that is not a beam keeps the either-position rule") {
	KT1_CHECK(ShotSeen(false, true, false));
	KT1_CHECK(ShotSeen(false, false, true));
	KT1_CHECK(!ShotSeen(false, false, false));
}
