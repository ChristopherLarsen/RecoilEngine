/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 terrain line-of-fire cases (HIT-LOF): the line a weapon's own target choice tests against the terrain, as the
// original draws it. Map units unless a case says elmos. The shooter is the original's medium tank (SizeZ 1.1 after the
// load clamps, so the line starts 2.2 up); the candidate stands 40 map units away on flat ground (the line ends 0.25 up).

#include <cmath>

#include "Game/KT1/Core/Targeting/TerrainBlock.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
struct V { float x, y, z; };

constexpr float TANK_SIZE_Z = 1.1f;   // PARITY:HIT-VOL UEL0201 SizeZ after the load clamps

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// a ridge across the line: terrain height h for x in [x0, x1], flat ground elsewhere; a segment is blocked when any
// point along it (sampled every 0.01) is below the terrain
struct Ridge {
	float x0, x1, h;
	int calls = 0;
	bool operator()(const V& a, const V& b) {
		calls++;
		for (int i = 0; i <= 1000; i++) {
			const float k = i / 1000.0f;
			const float x = a.x + (b.x - a.x) * k, y = a.y + (b.y - a.y) * k;
			const float g = (x >= x0 && x <= x1) ? h : 0.0f;
			if (y < g) return true;
		}
		return false;
	}
};

const V SHOOTER{ 0, 0, 0 };
const V TARGET{ 40, 0, 0 };
} // namespace

KT1_CASE("HIT-LOF-ENDS", "HIT-LOF: the line starts SizeZ x 2 above the shooter and ends 0.25 above the candidate") {
	KT1_CHECK(LOF_RISE_PER_SIZE_Z == 2.0f && LOF_END_RISE_MU == 0.25f);   // PARITY:faf-re AI_TestForTerrainBlockage
	V seen[2]{};
	Ridge none{ 0, 0, 0 };
	auto seg = [&](const V& a, const V& b) { seen[0] = a; seen[1] = b; return none(a, b); };
	KT1_CHECK(!TerrainBlocks(false, SHOOTER, TANK_SIZE_Z * LOF_RISE_PER_SIZE_Z, TARGET, LOF_END_RISE_MU, LofArc::None, seg));
	KT1_CHECK(Near(seen[0].y, 2.2f) && seen[0].x == 0.0f && Near(seen[1].y, 0.25f) && seen[1].x == 40.0f);
	// the same in elmos (8 a map unit): 17.6 up at the shooter, 2 up at the candidate
	const V se{ 0, 100, 0 }, te{ 320, 96, 0 };
	auto segE = [&](const V& a, const V& b) { seen[0] = a; seen[1] = b; return false; };
	TerrainBlocks(false, se, TANK_SIZE_Z * LOF_RISE_PER_SIZE_Z * 8.0f, te, LOF_END_RISE_MU * 8.0f, LofArc::None, segE);
	KT1_CHECK(Near(seen[0].y, 117.6f) && Near(seen[1].y, 98.0f));
}

KT1_CASE("HIT-LOF-ARC", "HIT-LOF: an arc is four segments, the low arc rising 0.5 and the high 2.0 of the factors x a quarter's length") {
	KT1_CHECK(LOF_ARC_FACTORS[0] == 0.707f && LOF_ARC_FACTORS[1] == 0.293f && LOF_ARC_FACTORS[2] == -0.293f && LOF_ARC_FACTORS[3] == -0.707f);
	KT1_CHECK(LOF_LOW_ARC_SCALE == 0.5f && LOF_HIGH_ARC_SCALE == 2.0f);   // PARITY:faf-re AI_TestForTerrainBlockage
	const V s{ 0, 2.2f, 0 }, e{ 40, 0.25f, 0 };
	V p[5];
	KT1_CHECK(LofPoints(s, e, LofArc::None, p) == 2);
	KT1_CHECK(LofPoints(s, e, LofArc::Low, p) == 5);
	// quarter (10, -0.4875, 0), its length 10.011876; each point adds the quarter and factor x length x 0.5
	const float low[5] = { 2.2f, 5.251698f, 6.230938f, 4.276698f, 0.25f };
	for (int i = 0; i < 5; i++) KT1_CHECK(Near(p[i].x, 10.0f * i) && Near(p[i].y, low[i]) && p[i].z == 0.0f);
	KT1_CHECK(LofPoints(s, e, LofArc::High, p) == 5);
	const float high[5] = { 2.2f, 15.869293f, 21.248753f, 14.894294f, 0.25f };
	for (int i = 0; i < 5; i++) KT1_CHECK(Near(p[i].x, 10.0f * i) && Near(p[i].y, high[i]));
	KT1_CHECK(LofArcOf("low") == LofArc::Low && LofArcOf("high") == LofArc::High);
	KT1_CHECK(LofArcOf("none") == LofArc::None && LofArcOf("drop") == LofArc::None && LofArcOf("") == LofArc::None);
}

KT1_CASE("HIT-LOF-RIDGE", "HIT-LOF: a ridge blocks the straight shot first, then the low arc, never the high arc it clears") {
	const float rise = TANK_SIZE_Z * LOF_RISE_PER_SIZE_Z;
	Ridge r4{ 18, 22, 4 };   // above the straight line (1.2 at x 20), under the low arc (6.2)
	KT1_CHECK(TerrainBlocks(false, SHOOTER, rise, TARGET, LOF_END_RISE_MU, LofArc::None, r4));
	KT1_CHECK(r4.calls == 1);
	KT1_CHECK(!TerrainBlocks(false, SHOOTER, rise, TARGET, LOF_END_RISE_MU, LofArc::Low, r4));
	Ridge r8{ 18, 22, 8 };   // over the low arc, under the high arc (21.2)
	KT1_CHECK(TerrainBlocks(false, SHOOTER, rise, TARGET, LOF_END_RISE_MU, LofArc::Low, r8));
	KT1_CHECK(r8.calls == 2);   // the second segment meets it; the test stops there
	KT1_CHECK(!TerrainBlocks(false, SHOOTER, rise, TARGET, LOF_END_RISE_MU, LofArc::High, r8));
	Ridge low{ 18, 22, 1 };   // under the straight line: nothing blocks
	KT1_CHECK(!TerrainBlocks(false, SHOOTER, rise, TARGET, LOF_END_RISE_MU, LofArc::None, low));
}

KT1_CASE("HIT-LOF-AIR", "HIT-LOF: an airborne shooter is never blocked and tests no segment") {
	Ridge wall{ 0, 40, 1000 };
	KT1_CHECK(!TerrainBlocks(true, SHOOTER, 2.2f, TARGET, LOF_END_RISE_MU, LofArc::None, wall));
	KT1_CHECK(!TerrainBlocks(true, SHOOTER, 2.2f, TARGET, LOF_END_RISE_MU, LofArc::High, wall));
	KT1_CHECK(wall.calls == 0);
	KT1_CHECK(TerrainBlocks(false, SHOOTER, 2.2f, TARGET, LOF_END_RISE_MU, LofArc::High, wall));
}
