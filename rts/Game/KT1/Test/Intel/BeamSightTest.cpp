/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 07-006: beam visibility by sight of the beam's far end (Core/Intel/BeamSight.h).

#include "../KT1Test.h"

#include "Game/KT1/Core/Intel/BeamSight.h"
#include "Game/KT1/Core/IntelCoverage/PointSight.h"

using KT1::Core::Intel::ShotSeen;
using KT1::Core::Intel::ShotSeenBy;
using KT1::Core::IntelCoverage::PointSeen;
using KT1::Core::IntelCoverage::WaterSight;

namespace {
struct Viewer { float vision, water; };   // at x = 0
struct Shot { float x, y, dx = 0.0f, dy = 0.0f; bool friendly = false, always = false, beam = false; };

bool Sees(const Viewer& v, const Shot& s) {
	const auto at = [&](float x, float y) {
		return PointSeen(y, 0.0f, [&] { return x <= v.vision; }, [&] { return x <= v.water ? WaterSight::Seen : WaterSight::Hidden; });
	};
	return ShotSeenBy(s.friendly, s.always, s.beam, [&] { return at(s.x, s.y); }, [&] { return at(s.x + s.dx, s.y + s.dy); });
}
} // namespace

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

KT1_CASE("DS-000265", "a shot under water is seen by water vision only, one above by ordinary vision only") {
	const Viewer frigate{256.0f, 128.0f}, sonarShip{256.0f, 448.0f};
	KT1_CHECK(!Sees(frigate, {200.0f, -20.0f}));   // a torpedo in ordinary sight, past water vision
	KT1_CHECK(Sees(frigate, {100.0f, -20.0f}));
	KT1_CHECK(Sees(frigate, {200.0f, 5.0f}));
	KT1_CHECK(Sees(sonarShip, {300.0f, -20.0f}));
	KT1_CHECK(!Sees(sonarShip, {300.0f, 5.0f}));
	KT1_CHECK(Sees(frigate, {400.0f, -20.0f, 0.0f, 0.0f, true}));          // the viewer's own side
	KT1_CHECK(Sees(frigate, {400.0f, -20.0f, 0.0f, 0.0f, false, true}));   // always visible
	KT1_CHECK(Sees(frigate, {200.0f, -2.0f, 0.0f, 5.0f}));                 // surfaces with its next step
	KT1_CHECK(!Sees(frigate, {200.0f, -20.0f, 5.0f, 0.0f}));
	KT1_CHECK(!Sees(frigate, {100.0f, 5.0f, 100.0f, -25.0f, false, false, true}));   // a beam into unseen water
	KT1_CHECK(Sees(frigate, {200.0f, 5.0f, -100.0f, -25.0f, false, false, true}));
}
