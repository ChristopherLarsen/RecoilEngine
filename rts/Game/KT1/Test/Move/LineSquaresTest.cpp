/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/LineSquares.h, engine-free: a line test that reads each square once answers as one that reads them at every sample.

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/LineSquares.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

using namespace KT1::Core::Move;

namespace {

constexpr int SIDE = 48;
constexpr float SQ = 8.0f;
struct P { float x, z; };

struct Field {
	std::vector<char> ground, built;
	float hx = 0, hz = 0;
	int startX = -1, startZ = -1;   // the exempt start square
	mutable int reads = 0;

	bool Box(const P& p, SquareBox& b) const {
		const float x0 = p.x - hx, x1 = p.x + hx, z0 = p.z - hz, z1 = p.z + hz;
		if (x0 < 0 || z0 < 0 || x1 > SIDE * SQ || z1 > SIDE * SQ) return false;
		b.x0 = std::clamp(int(x0 / SQ), 0, SIDE - 1);
		b.z0 = std::clamp(int(z0 / SQ), 0, SIDE - 1);
		b.x1 = std::clamp(std::max(b.x0, int(std::ceil(x1 / SQ)) - 1), 0, SIDE - 1);
		b.z1 = std::clamp(std::max(b.z0, int(std::ceil(z1 / SQ)) - 1), 0, SIDE - 1);
		return true;
	}
	bool Blocked(const SquareBox& b) const {
		for (int z = b.z0; z <= b.z1; z++)
			for (int x = b.x0; x <= b.x1; x++) {
				reads++;
				if (ground[z * SIDE + x]) return true;
			}
		return false;
	}
	bool Structure(int x, int z) const {
		reads++;
		return !(x == startX && z == startZ) && built[z * SIDE + x];
	}
};

// LineFits as it was
bool Plain(const Field& f, const P& a, const P& d, int steps, bool structures) {
	for (int k = 1; k <= steps; k++) {
		const P p{a.x + d.x * (float(k) / steps), a.z + d.z * (float(k) / steps)};
		SquareBox b;
		if (!f.Box(p, b) || f.Blocked(b)) return false;
		if (structures && f.Structure(int(p.x / SQ), int(p.z / SQ))) return false;
	}
	return true;
}

} // namespace

KT1_CASE("MOVE-LINE-SQUARES", "a line test that reads each square once gives the plain test's answer, blocked or open, on a structure or off the map") {
	std::mt19937 rng(7);
	const auto real = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
	int open = 0, shut = 0, differ = 0, exempt = 0;
	long plainReads = 0, onceReads = 0;
	for (int map = 0; map < 200; map++) {
		Field f;
		f.ground.assign(SIDE * SIDE, 0);
		f.built.assign(SIDE * SIDE, 0);
		const float share = real(0.0f, 0.02f);
		for (char& c : f.ground) c = real(0, 1) < share;
		for (char& c : f.built) c = real(0, 1) < share;
		for (int n = 0; n < 200; n++) {
			f.hx = real(3.0f, 24.0f);
			f.hz = (n & 1) ? f.hx : real(3.0f, 24.0f);
			// from inside the map to inside, or past its edge
			P a{real(0, SIDE * SQ), real(0, SIDE * SQ)}, b{real(-20, SIDE * SQ + 20), real(-20, SIDE * SQ + 20)};
			if (n % 7 == 0) b.z = a.z;                                          // along a row
			if (n % 11 == 0) a = {std::floor(a.x / SQ) * SQ, a.z};              // from a square's boundary
			const bool structures = (n % 3) != 0;
			f.startX = f.startZ = -1;
			if (structures && n % 5 == 0) {                                     // a start on a structure is left freely
				f.startX = std::min(int(a.x / SQ), SIDE - 1);
				f.startZ = std::min(int(a.z / SQ), SIDE - 1);
				f.built[f.startZ * SIDE + f.startX] = 1;
				exempt++;
			}
			const P d{b.x - a.x, b.z - a.z};
			const int steps = std::max(1, int(std::ceil(std::hypot(d.x, d.z) / (SQ * 0.25f))));
			const auto fast = [&](bool again) {
				return LineClear(steps, structures, again,
					[&](int k) { return P{a.x + d.x * (float(k) / steps), a.z + d.z * (float(k) / steps)}; },
					[&](const P& p, SquareBox& box) { return f.Box(p, box); },
					[&](const SquareBox& box) { return f.Blocked(box); },
					[&](const P& p) { return MapSquare{int(p.x / SQ), int(p.z / SQ)}; },
					[&](const MapSquare& s) { return f.Structure(s.x, s.z); });
			};
			f.reads = 0;
			const bool plain = Plain(f, a, d, steps, structures);
			plainReads += f.reads;
			const bool same = fast(true) == plain;
			f.reads = 0;
			differ += (fast(false) != plain) || !same;
			onceReads += f.reads;
			(plain ? open : shut)++;
		}
	}
	KT1_CHECK_EQ(differ, 0);
	KT1_CHECK(open > 2000 && shut > 2000 && exempt > 1000);
	KT1_CHECK(onceReads * 2 < plainReads);   // the point of it
}
