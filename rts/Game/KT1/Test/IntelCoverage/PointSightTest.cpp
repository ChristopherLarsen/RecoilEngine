/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IntelCoverage/PointSight.h, DS-000098: a point under water is seen by water vision, not by ordinary vision.

#include "../KT1Test.h"

#include "Game/KT1/Core/IntelCoverage/FieldReach.h"
#include "Game/KT1/Core/Intel/BeamSight.h"
#include "Game/KT1/Core/IntelCoverage/PointSight.h"
#include "Game/KT1/Core/Projectiles/ParticleRoom.h"

using namespace KT1::Core::IntelCoverage;

namespace {
	// an observer at the origin with its two radii, elmos
	struct Observer {
		float vision, water;
		bool Sees(float x, float y) const {
			return PointSeen(y, 0.0f, [&] { return InCircle(x, 0.0f, 0.0f, 0.0f, vision); },
				[&] { return InCircle(x, 0.0f, 0.0f, 0.0f, water) ? WaterSight::Seen : WaterSight::Hidden; });
		}
	};
}

KT1_CASE("INT-DS98-POINT-SIGHT", "DS-000098 a point under water needs water vision, one above it ordinary vision") {
	const Observer frigate{256.0f, 128.0f}, sub{256.0f, 256.0f}, destroyer{256.0f, 352.0f}, scout{192.0f, 0.0f};
	KT1_CHECK(!frigate.Sees(200.0f, -20.0f));    // the leak: inside vision, outside water vision
	KT1_CHECK(frigate.Sees(100.0f, -20.0f));
	KT1_CHECK(!frigate.Sees(300.0f, -20.0f));
	KT1_CHECK(frigate.Sees(200.0f, 5.0f));       // above the water
	KT1_CHECK(frigate.Sees(200.0f, 0.0f));       // on the surface
	KT1_CHECK(sub.Sees(200.0f, -20.0f));
	KT1_CHECK(destroyer.Sees(300.0f, -20.0f));   // water vision reaches further than vision
	KT1_CHECK(!destroyer.Sees(300.0f, 5.0f));
	KT1_CHECK(!scout.Sees(100.0f, -20.0f));      // no water vision
}

KT1_CASE("INT-ONE-SIGHT", "RR-5: a shot, an effect or a sound is seen where units are: behind a ridge, and no further than vision") {
	const float vision = 208.0f;
	struct Engine { bool ridge; float x; bool Sees() const { return !ridge && x <= 1.5f * 208.0f; } };   // its map: blocked by hills, longer for the air
	const auto seen = [&](bool rule, bool ridge, float x) {
		const Sight ours = !rule ? Sight::NoRule : InCircle(x, 0.0f, 0.0f, 0.0f, vision) ? Sight::Seen : Sight::Hidden;
		return PointSeen(5.0f, 0.0f, [&] { return SeenOr(ours, [&] { return Engine{ridge, x}.Sees(); }); }, [] { return Sight::Hidden; });
	};
	KT1_CHECK(seen(true, true, 200.0f) && !seen(false, true, 200.0f));     // behind a ridge
	KT1_CHECK(!seen(true, false, 300.0f) && seen(false, false, 300.0f));   // a shell over fogged ground
	KT1_CHECK(seen(true, false, 100.0f));
}

KT1_CASE("INT-OFF-MAP", "RR-5: nobody sees a point off the map, however near a unit stands; an own shot keeps its far-view mark only") {
	const auto at = [](float x, float z) { return GridSight(x, z, 4096.0f, 2048.0f, [] { return true; }); };   // in a unit's circle
	KT1_CHECK(at(0.0f, 0.0f) == Sight::Seen && at(4095.0f, 2047.0f) == Sight::Seen);
	KT1_CHECK(at(-1.0f, 5.0f) == Sight::Hidden && at(4096.0f, 5.0f) == Sight::Hidden);
	KT1_CHECK(at(5.0f, -1.0f) == Sight::Hidden && at(5.0f, 2048.0f) == Sight::Hidden);
	KT1_CHECK(GridSight(5.0f, 5.0f, 4096.0f, 2048.0f, [] { return false; }) == Sight::Hidden);
	using namespace KT1::Core::Intel;
	const auto fog = [] { return false; };
	KT1_CHECK(ShotSeenBy(true, false, fog, fog));                       // the mark: always
	KT1_CHECK(!OwnShown(true, false, false) && !OwnShown(false, false, false));   // off the map: neither model nor effect
	KT1_CHECK(!OwnShown(true, true, false) && OwnShown(false, true, false));   // on it, outside the playable area
	KT1_CHECK(OwnShown(true, true, true));
}

KT1_CASE("INT-OFF-MAP-UNASKED", "RR-24: off the map a layer that asks for sight is not made; one that never asks is made and drawn, own or not") {
	using namespace KT1::Core::Projectiles;
	const bool sight = GridSight(-40.0f, 5.0f, 4096.0f, 2048.0f, [] { return true; }) == Sight::Seen;
	const bool seen = HitSeen(true, [&] { return HitSighted(sight, false, 0); });
	KT1_CHECK(!LayerAsked(seen, false, false) && LayerAsked(seen, false, true));
	int asked = 0;
	const auto own = [&] { ++asked; return KT1::Core::Intel::OwnShown(false, false, false); };
	KT1_CHECK(EffectDrawn(DrawnToItsEnd(true, true), own) && EffectDrawn(DrawnToItsEnd(false, true), own));
	KT1_CHECK_EQ(asked, 0);                                             // neither the sight nor the map's edge
	KT1_CHECK(!EffectDrawn(DrawnToItsEnd(false, false), own));          // one that asks, drawn by the sight of now
}

KT1_CASE("INT-DS98-NO-RULE", "DS-000098 without the coverage rule every point has ordinary sight") {
	const auto none = [] { return WaterSight::NoRule; };
	KT1_CHECK(PointSeen(-20.0f, 0.0f, [] { return true; }, none));
	KT1_CHECK(!PointSeen(-20.0f, 0.0f, [] { return false; }, none));
}
