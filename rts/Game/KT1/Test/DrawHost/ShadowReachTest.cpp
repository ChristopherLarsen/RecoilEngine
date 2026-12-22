/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw host, engine-free: which shadows can fall into the view (Core/DrawHost/ShadowReach.h)

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/DrawHost/ShadowReach.h"

using KT1::Core::DrawHost::ShadowSweep;

namespace {

// a box as a view: 0..100 on each axis, normals inwards
constexpr float BOX[6][4] = {{1, 0, 0, 0}, {-1, 0, 0, 100}, {0, 1, 0, 0}, {0, -1, 0, 100}, {0, 0, 1, 0}, {0, 0, -1, 100}};

ShadowSweep Light(float x, float y, float z) {
	const float n = std::sqrt(x * x + y * y + z * z);
	ShadowSweep s;
	s.dir[0] = x / n;
	s.dir[1] = y / n;
	s.dir[2] = z / n;
	s.farthest = 1000.0f;
	return s;
}

} // namespace

KT1_CASE("DRAWHOST-SHADOW-REACH", "a shadow counts while the caster, or its way along the light, can be in the view") {
	const auto reaches = [](const ShadowSweep& s, float x, float y, float z, float r = 5.0f) { return s.Reaches(BOX, 6, x, y, z, r); };
	const ShadowSweep east = Light(1, -1, 0);
	KT1_CHECK(reaches(east, 50, 10, 50));            // in the view
	KT1_CHECK(reaches(east, -20, 40, 50));           // west of it, high enough to throw its shadow in
	KT1_CHECK(!reaches(east, -20, 5, 50));           // west, its shadow ends before the view
	KT1_CHECK(!reaches(east, 120, 40, 50));          // east, the shadow goes away
	KT1_CHECK(!reaches(east, 50, 40, -20));          // beside the light's way
	KT1_CHECK(reaches(east, 103, 40, 50));           // the edge, still in by its radius
	KT1_CHECK(reaches(Light(0, -1, 0), 50, 300, 50) && !reaches(Light(0, -1, 0), 120, 300, 50));   // straight from above
	const ShadowSweep level = Light(1, 0, 0);        // on the horizon: as far as it can go
	KT1_CHECK(reaches(level, -900, 20, 50) && !reaches(level, -1200, 20, 50));
}

KT1_CASE("DRAWHOST-SHADOW-SAFE", "no caster is dropped while any part of its swept shadow is in the view") {
	const ShadowSweep lights[] = {Light(1, -1, 0), Light(1, -0.3f, 2), Light(-1, -2, -1), Light(0, -1, 0)};
	bool safe = true;
	int dropped = 0;
	for (const auto& s: lights) {
		for (float x = -200; x <= 300; x += 25) for (float y = 0; y <= 150; y += 25) for (float z = -200; z <= 300; z += 25) {
			const float r = 8.0f, length = s.Length(y, r);
			bool seen = false;
			for (float t = 0; t <= length; t += 2.0f) {   // the middle's way: in the view, so the shadow is
				const float px = x + s.dir[0] * t, py = y + s.dir[1] * t, pz = z + s.dir[2] * t;
				seen |= px >= 0 && px <= 100 && py >= 0 && py <= 100 && pz >= 0 && pz <= 100;
			}
			const bool kept = s.Reaches(BOX, 6, x, y, z, r);
			safe &= kept || !seen;
			dropped += !kept;
		}
	}
	KT1_CHECK(safe && dropped > 0);
}
