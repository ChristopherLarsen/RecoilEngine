/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 beam versus projectile cases (07-077): the segment-sphere distance and the hit rules, worked by hand.

#include <cmath>

#include "Game/KT1/Core/Projectiles/BeamHit.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
} // namespace

KT1_CASE("PRJ-BEAMHIT-GEOM", "07-077: first contact along the beam with a sphere; a miss behind, past the end, or to the side") {
	// entry at 50 - sqrt(2^2 - 1^2) = 50 - sqrt(3)
	const float d = SegmentSphereDist(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{50, 1, 0}, 2);
	KT1_CHECK(Near(d, 50 - std::sqrt(3.0f), 0.01f));
	KT1_CHECK(SegmentSphereDist(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{50, 5, 0}, 2) == -1);
	KT1_CHECK(SegmentSphereDist(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{-50, 0, 0}, 2) == -1);
	KT1_CHECK(SegmentSphereDist(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{150, 0, 0}, 2) == -1);
	KT1_CHECK(SegmentSphereDist(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{1, 0, 0}, 2) == 0);
}

KT1_CASE("PRJ-BEAMHIT-RULES", "07-077: own army never; missile class only a defense beam aimed at it; others unless ally-ignoring ally beam") {
	KT1_CHECK(!BeamMayHit(true, false, false, false, false, false));    // own army
	KT1_CHECK(!BeamMayHit(true, true, true, true, false, false));       // own army, even a defense beam aimed at it
	KT1_CHECK(!BeamMayHit(false, true, false, true, false, false));     // missile class, non-defense beam
	KT1_CHECK(!BeamMayHit(false, true, true, false, false, false));     // missile class, defense beam aimed elsewhere
	KT1_CHECK(BeamMayHit(false, true, true, true, false, false));       // missile class, defense beam aimed at it
	KT1_CHECK(BeamMayHit(false, false, false, false, false, false));    // other projectile, enemy beam
	KT1_CHECK(!BeamMayHit(false, false, false, false, true, true));     // other projectile, ally beam it ignores
	KT1_CHECK(BeamMayHit(false, false, false, false, false, true));     // other projectile, ally beam it does not ignore
}
