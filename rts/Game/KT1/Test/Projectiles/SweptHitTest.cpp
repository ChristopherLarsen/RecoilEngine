/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 swept collision cases (07-042, CMB-016 v2): one segment a tick, the earliest hit wins; the
// water crossing, the homing projectile test and the short-move threshold, worked by hand.

#include <cmath>
#include <limits>
#include <vector>

#include "Game/KT1/Core/Projectiles/SweptHit.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;
bool Near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

struct Cand {
	float dist;
	const char* name;
};
} // namespace

KT1_CASE("PRJ-SWEPT-EARLIEST", "07-042: on (0,0,0)->(100,0,0) a unit at 30 beats terrain at 60 and water at 80; a tie keeps the first; NaN never wins") {
	float frac = 0;
	const float unitDistSq = SegmentPointDistSq(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{30, 0, 0}, frac);
	KT1_CHECK(unitDistSq == 0 && Near(frac, 0.3f, 0.001f));
	const std::vector<Cand> cands = {{80, "water"}, {60, "terrain"}, {30, "unit"}};
	KT1_CHECK(EarliestHit(cands) == 2);
	const std::vector<Cand> tie = {{30, "unit"}, {30, "terrain"}};
	KT1_CHECK(EarliestHit(tie) == 0);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const std::vector<Cand> withNan = {{nan, "bad"}, {50, "ok"}};
	KT1_CHECK(EarliestHit(withNan) == 1);
	const std::vector<Cand> onlyNan = {{nan, "bad"}};
	KT1_CHECK(EarliestHit(onlyNan) == -1);
	KT1_CHECK(ShortMove(0.08f) && !ShortMove(0.09f));
}

KT1_CASE("PRJ-SWEPT-WATER", "07-042: (0,10,0)->(0,-10,0) crosses y=0 at 10; terrain at 5 wins (no water hit), terrain at 15 loses to the water") {
	const float water = WaterCrossDist(V3{0, 10, 0}, V3{0, -10, 0}, 0);
	KT1_CHECK(Near(water, 10, 0.01f));
	KT1_CHECK(Near(WaterCrossDist(V3{0, -10, 0}, V3{0, 10, 0}, 0), 10, 0.01f));   // leaving, too
	KT1_CHECK(WaterCrossDist(V3{0, 10, 0}, V3{0, 20, 0}, 0) == -1);
	KT1_CHECK(WaterCrossDist(V3{0, 10, 0}, V3{10, 10, 0}, 0) == -1);
	const std::vector<Cand> terrainNear = {{water, "water"}, {5, "terrain"}};
	KT1_CHECK(EarliestHit(terrainNear) == 1);
	const std::vector<Cand> terrainFar = {{water, "water"}, {15, "terrain"}};
	KT1_CHECK(EarliestHit(terrainFar) == 0);
}

KT1_CASE("PRJ-SWEPT-HOMING", "07-042: a projectile beside the segment's midpoint hits within its velocity squared plus slack, though both endpoints miss it") {
	float frac = 0;
	const float distSq = SegmentPointDistSq(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{50, 10, 0}, frac);
	KT1_CHECK(Near(distSq, 100, 0.01f) && Near(frac, 0.5f, 0.001f));
	const float limit = 100 + HomingSlackSq(8);   // |vel|^2 (10 elmos a step), slack 0.52 mu^2
	KT1_CHECK(distSq <= limit);
	KT1_CHECK(50 * 50 + 10 * 10 > limit);         // each endpoint is 2600 elmos^2 away: a miss
	float endFrac = 0;
	KT1_CHECK(SegmentPointDistSq(V3{0, 0, 0}, V3{1, 0, 0}, 100, V3{150, 0, 0}, endFrac) == 2500 && endFrac == 1);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	float nanFrac = 0;
	SegmentPointDistSq(V3{0, 0, 0}, V3{nan, 0, 0}, 100, V3{50, 0, 0}, nanFrac);
	KT1_CHECK(nanFrac == 1);
}

KT1_CASE("PRJ-SWEPT-ENTITY-SEGMENT", "DS-000010: a 100-elmo move from (0,0,0) along x is stretched 1.05% at both ends; a 0.05-elmo move becomes a 8.4-elmo sphere chord; a zero move stands vertical") {
	V3 a, b;
	EntitySegment(V3{0, 0, 0}, V3{100, 0, 0}, a, b);
	KT1_CHECK(Near(a.x, -1.05f, 0.001f) && Near(b.x, 101.05f, 0.001f) && a.y == 0 && b.z == 0);
	EntitySegment(V3{5, 0, 0}, V3{0.05f, 0, 0}, a, b);
	KT1_CHECK(Near(a.x, 5 - 8.4f, 0.001f) && Near(b.x, 5 + 8.4f, 0.001f));
	EntitySegment(V3{0, 2, 0}, V3{0, 0, 0}, a, b);
	KT1_CHECK(Near(a.y, 2 - 8.4f, 0.001f) && Near(b.y, 2 + 8.4f, 0.001f) && a.x == 0 && b.x == 0);
}
