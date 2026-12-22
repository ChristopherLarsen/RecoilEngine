/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 released-case rows without a test (UNTESTED.md): CMB-003-H and CMB-003-J. The expected values are the released case
// text: a ridge the straight probe meets blocks a direct shot; a high-arc weapon whose hump probe clears it is not blocked.
// Map units; the shooter is the original's medium tank (SizeZ 1.1), the enemy stands 10 away on flat ground.

#include <cmath>

#include "Game/KT1/Core/Targeting/TerrainBlock.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
struct P { float x, y, z; };

// terrain height h for x in [x0, x1], flat ground elsewhere; a segment is blocked when a point along it (every 0.001) is below
struct Ridge {
	float x0, x1, h;
	bool operator()(const P& a, const P& b) const {
		for (int i = 0; i <= 1000; i++) {
			const float k = i / 1000.0f, x = a.x + (b.x - a.x) * k, y = a.y + (b.y - a.y) * k;
			if (y < ((x >= x0 && x <= x1) ? h : 0.0f)) return true;
		}
		return false;
	}
};

const P SHOOTER{ 0, 0, 0 }, ENEMY{ 10, 0, 0 };
constexpr float RISE = 1.1f * LOF_RISE_PER_SIZE_Z;   // the tank's start rise, 2.2
} // namespace

KT1_CASE("CMB-003-H", "enemy at 10 behind a ridge the straight probe meets, no order: no target picked, no shot") {
	const Ridge ridge{ 4, 6, 4 };   // the straight probe is 1.2 high at x = 5
	KT1_CHECK(TerrainBlocks(false, SHOOTER, RISE, ENEMY, LOF_END_RISE_MU, LofArc::None, ridge));
}

KT1_CASE("CMB-003-J", "as H, high-arc weapon, ridge low enough that the hump probe clears it: fires") {
	const Ridge ridge{ 2, 3, 3 };   // the straight probe meets it (about 1.9 high), the high hump (5.2 at x = 2.5) clears it
	KT1_CHECK(TerrainBlocks(false, SHOOTER, RISE, ENEMY, LOF_END_RISE_MU, LofArc::None, ridge));
	KT1_CHECK(!TerrainBlocks(false, SHOOTER, RISE, ENEMY, LOF_END_RISE_MU, LofArc::High, ridge));
}
