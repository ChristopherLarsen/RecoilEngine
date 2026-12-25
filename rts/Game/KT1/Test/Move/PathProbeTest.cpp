/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/Arrival.h"
#include "Game/KT1/Core/Move/PathProbe.h"
#include "Game/KT1/Core/Move/Field.h"
#include <algorithm>
#include <vector>

KT1_CASE("PATHPROBE-FIELD", "occupancy, overlapped cells, both wall axes, asymmetric extents and edge clipping") {
	KT1::Core::Move::Field index;
	struct Foot { int xsizeh, zsizeh, xsizeHi, zsizeHi; };
	unsigned rng=23;
	auto random = [&](int n) { rng=rng*1664525u+1013904223u; return int((rng>>8)%n); };
	for (int w: {1, 15, 63, 64, 65, 131}) {
		const int h=w+6;
		index.Reset(w,h);
		std::vector<unsigned> count(w*h), walls(w*h);
		for (int k=0; k<20000; ++k) {
			const int i=random(w*h);
			if (count[i] && random(3)) {
				if (--count[i]==0) { walls[i]=0; index.Vacated(i); }
			} else {
				const bool wall=random(5)==0;
				++count[i];
				walls[i]+=wall;
				index.Insert(i,wall);
			}
			KT1_CHECK(index.Empty(i)==(count[i]==0));
			const int x=random(w), z=random(h), d=1+random(8);
			for (bool column: {false,true}) {
				bool possible=false;
				for (int a=-d; a<=d; ++a) {
					const int px=x+(column?0:a), pz=z+(column?a:0);
					if (px>=0 && pz>=0 && px<w && pz<h) possible |= walls[pz*w+px]!=0;
				}
				KT1_CHECK(!possible || index.PossibleWall(x,z,d,column));
			}
			const int nx=std::clamp(x+random(5)-2,0,w-1), nz=std::clamp(z+random(5)-2,0,h-1);
			Foot f{random(3),random(3),random(3),random(3)};
			bool clear=true;
			for (int pass=0;pass<2; ++pass) {
				const int cx=pass?nx:(x+nx)/2, cz=pass?nz:(z+nz)/2;
				for (int a=std::max(0,cx-f.xsizeh);a<=std::min(w-1,cx+f.xsizeHi);++a)
					for (int b=std::max(0,cz-f.zsizeh);b<=std::min(h-1,cz+f.zsizeHi);++b)
						clear &= count[b*w+a]==0;
			}
			KT1_CHECK(clear || !index.Clear(x,z,nx,nz,f));
		}
		index.Reset();
		KT1_CHECK(!index.Active());
	}
}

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

KT1_CASE("PATHPROBE-WALLS-IN", "a box without a wall in it or beside it holds no square that the single wall test would keep") {
	KT1::Core::Move::Field field;
	KT1_CHECK(field.WallsIn(0, 0, 3, 3));   // not in use: ask in full
	constexpr int W = 100, H = 70;
	field.Reset(W, H);
	KT1_CHECK(!field.WallsIn(-50, -50, 200, 200));
	field.Insert(40 * W + 90, false);       // no wall
	KT1_CHECK(!field.WallsIn(0, 0, W - 1, H - 1));
	for (const int at : {3 * W + 5, 69 * W + 99, 33 * W + 47}) field.Insert(static_cast<unsigned>(at), true);
	constexpr int LOOK = 15, OPEN = 4;
	int without = 0;
	for (int z = 0; z < H; z += 3) {
		for (int x = 0; x < W; x += 3) {
			const int reach = LOOK + OPEN + 1;
			if (field.WallsIn(x - reach, z - reach, x + reach, z + reach)) continue;
			++without;
			for (int pz = std::max(0, z - LOOK); pz <= std::min(H - 1, z + LOOK); ++pz)
				for (int px = std::max(0, x - LOOK); px <= std::min(W - 1, x + LOOK); ++px)
					KT1_CHECK(!field.PossibleWall(px, pz, OPEN, true) && !field.PossibleWall(px, pz, OPEN, false));
		}
	}
	KT1_CHECK(without > 50);
}
