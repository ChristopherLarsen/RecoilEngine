/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/PathProbe.h"

KT1_CASE("PATHPROBE-WALL", "exhaustive nine-cell openings, asymmetric walls, terrain, edges and ignored immobiles") {
	using namespace KT1::Core::Move;
	// 0 floor, 1 terrain, 2 structure, 3 ignored immobile. Outside is terrain.
	bool valid = true;
	int cells[9];
	int hits = 0, misses = 0;
	for (int code = 0; code < (1 << 18); ++code) {
		for (int i = 0; i < 9; ++i) cells[i] = (code >> (2 * i)) & 3;
		const auto wall = [&](int i) { return (i < 0 || i >= 9) ? 1 : (cells[i] == 3 ? 0 : cells[i]); };
		for (int c = -1; c <= 9; ++c) {
			for (int width: {1, 2, 3, 5, 9, 15}) {
				const bool possible = PossibleStructureWall(c, 9, width, [&](int i) {
					if (i < 0 || i >= 9) { valid = false; return false; }
					return cells[i] >= 2;
				});
				if (wall(c)) continue;
				int lo = c, hi = c;
				while (c - lo < width && !wall(lo - 1)) --lo;
				while (hi - c < width && !wall(hi + 1)) ++hi;
				const bool match = SingleFileGap(hi - lo + 1, 1, width) && (wall(lo - 1) == 2 || wall(hi + 1) == 2);
				valid &= !match || possible;
				hits += match;
				misses += !possible;
			}
		}
	}
	KT1_CHECK(valid && hits > 0 && misses > 0);
}

KT1_CASE("PATHPROBE-STEP", "point steps retain probe sequence across mixed empty, occupied and blocked cells") {
	using namespace KT1::Core::Move;
	bool valid = true;
	int serial = 1, trial = 1, shortcuts = 0;
	for (int mask = 0; mask < 512; ++mask) {
		for (int z = 0; z < 5; ++z) for (int x = 0; x < 5; ++x) {
			for (int dx: {-2, 0, 2}) for (int dz: {-2, 0, 2}) {
				const int nx = x + dx, nz = z + dz;
				if ((!dx && !dz) || nx < 0 || nz < 0 || nx >= 5 || nz >= 5) continue;
				const auto empty = [&](int i, int j) {
					valid &= i >= 0 && j >= 0 && i < 5 && j < 5;
					return (mask & (1 << ((i + j * 5) % 9))) == 0;
				};
				const bool expected = empty(nx, nz) && empty(x + dx / 2, z + dz / 2);
				const bool clear = ClearPointStep(x, z, nx, nz, empty, [&] { ++trial; });
				if (!clear) ++trial; // normal collision probe
				shortcuts += clear;
				++serial;
				valid &= clear == expected && trial == serial;
			}
		}
	}
	KT1_CHECK(valid && shortcuts > 0 && shortcuts < serial - 1);
}

KT1_CASE("PATHPROBE-LAND", "dry ground keeps stock float order, shore boundary and depth gates") {
	using namespace KT1::Core::Move;
	KT1_CHECK(!DryGround(0.f,0.f));
	KT1_CHECK(!DryGround(-0.01f,1.f));
	KT1_CHECK(!DryGround(0.5f,-0.5f));
	KT1_CHECK(DryGround(0.f,0.1f));
	for (float h: {0.f,0.1f,1.f,20.f}) for (float minD: {0.f,1.f,-1.f}) {
		if (!DryGround(h,minD)) continue;
		for (float depth: {-1.f,0.f,1.f}) for (float speed: {0.f,0.1f,1.f,1.3f})
		for (int i=0;i<=1024;++i) {
			const float slope=i/1024.f;
			float stock=0;
			if (slope<=0.75f && -h<=depth) {
				stock=1.f/(1.f+slope*1.7f);
				stock*=((h<0.f)? 0.f:1.f);
				stock*=((h > -minD)? 1.f:0.5f);
			}
			KT1_CHECK(LandSpeed(h,slope,0.75f,depth,1.7f)*speed==stock*speed);
		}
	}
}
