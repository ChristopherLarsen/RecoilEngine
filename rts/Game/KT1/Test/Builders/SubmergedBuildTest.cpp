/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Builders SubmergedBuild: the submerged build ban (03-085).

#include "Game/KT1/Core/Builders/SubmergedBuild.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Builders::SubmergedBuildBlocked;

KT1_CASE("BLDR-SUBMERGED-BUILD", "a settled submerged submarine is blocked; surfaced or transiting and non-submarines are not") {
	KT1_CHECK(SubmergedBuildBlocked(true, true));    // submarine, settled submerged
	KT1_CHECK(!SubmergedBuildBlocked(true, false));  // submarine surfaced, or still transiting
	KT1_CHECK(!SubmergedBuildBlocked(false, false)); // non-submarine (its layer is never "sub", even below y=0 in the shallows)
	KT1_CHECK(!SubmergedBuildBlocked(false, true));  // a non-submarine is never blocked
}
