/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Builders SubmergedBuild: the submerged build ban (03-085).

#include "Game/KT1/Core/Builders/SubmergedBuild.h"
#include "Game/KT1/Core/SubDive/DiveState.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Builders::SubmergedBuildBlocked;

KT1_CASE("BLDR-SUBMERGED-BUILD", "a submarine cannot build from the start of descent until fully surfaced") {
	using KT1::Core::SubDive::BelowSurface;
	KT1_CHECK(SubmergedBuildBlocked(true, BelowSurface(true, true)));   // descending
	KT1_CHECK(SubmergedBuildBlocked(true, BelowSurface(false, true)));  // ascending
	KT1_CHECK(SubmergedBuildBlocked(true, true));    // submarine, settled submerged
	KT1_CHECK(!SubmergedBuildBlocked(true, false));  // submarine fully surfaced
	KT1_CHECK(!SubmergedBuildBlocked(false, false)); // non-submarine (its layer is never "sub", even below y=0 in the shallows)
	KT1_CHECK(!SubmergedBuildBlocked(false, true));  // a non-submarine is never blocked
	KT1_CHECK(!SubmergedBuildBlocked(true, true, true));   // a mobile factory (UES0401) builds below
}
