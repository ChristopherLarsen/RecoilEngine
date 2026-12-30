/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003 R1, ties: of the reachable points as near the goal as the redirect's, the one nearest the unit. Every point asked is a fill, and
// one out of reach fills up to its limit (4 ms), so 16 of them held a step for 60 to 130 ms (whole-map march, 29 December). Two ways to
// the same point: all in turn, or the nearest first until none left can be nearer. No engine include.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Orders {

struct TieAsk {
	float gx = 0, gz = 0;            // the goal
	float ux = 0, uz = 0;            // the unit
	float mapX = 0, mapZ = 0;
	float tolerance = 0;             // slack on "as near the goal"
	int32_t points = 0;
	bool exact = false;              // the point is the footprint's place at the answer, not the point asked
};

// what a fill says of a point: whether it was reached, and the footprint's place there
struct TieAnswer { bool reached = false, hasPlace = false; float x = 0, z = 0; };

inline float TieGap2(float ax, float az, float bx, float bz) { return (ax - bx) * (ax - bx) + (az - bz) * (az - bz); }

// point(k, x, z): tie point k. ask(k, x, z): its TieAnswer. (nx, nz): the redirect's point, replaced by the better one. r: its distance from the goal
template<class Point, class Ask>
void BreakTiesInTurn(const TieAsk& t, float r, const Point& point, const Ask& ask, float& nx, float& nz) {
	float bd = TieGap2(nx, nz, t.ux, t.uz);
	for (int32_t k = 0; k < t.points; ++k) {
		float px = 0, pz = 0;
		point(k, px, pz);
		if (!(px > 0 && pz > 0 && px < t.mapX && pz < t.mapZ))
			continue;
		const TieAnswer a = ask(k, px, pz);
		if (a.reached && a.hasPlace && t.exact) {
			px = a.x;
			pz = a.z;
		}
		const float d = TieGap2(px, pz, t.ux, t.uz);
		if (a.reached && d < bd && TieGap2(px, pz, t.gx, t.gz) <= (r + t.tolerance) * (r + t.tolerance)) {
			nx = px;
			nz = pz;
			bd = d;
		}
	}
}

// The turns above keep the least distance to the unit, the first of equal ones. So a point farther than the best so far needs no answer
template<class Point, class Ask>
void BreakTiesNearest(const TieAsk& t, float r, const Point& point, const Ask& ask, float& nx, float& nz) {
	constexpr int32_t MOST = 64;
	constexpr float SNAP = 12;       // DESIGN: elmos; a reached point's place lies within a square (8) of it on each axis, 11.4 slanted
	if (t.points > MOST) {
		BreakTiesInTurn(t, r, point, ask, nx, nz);
		return;
	}
	struct Spot { float least; int32_t k; float x, z; };
	std::array<Spot, MOST> spots;
	int32_t n = 0;
	float bd = TieGap2(nx, nz, t.ux, t.uz);
	for (int32_t k = 0; k < t.points; ++k) {
		Spot s{0, k, 0, 0};
		point(k, s.x, s.z);
		if (!(s.x > 0 && s.z > 0 && s.x < t.mapX && s.z < t.mapZ))
			continue;
		s.least = TieGap2(s.x, s.z, t.ux, t.uz);
		if (t.exact) {
			const float near = std::max(std::sqrt(s.least) - SNAP, 0.0f);
			s.least = near * near;
		}
		if (s.least < bd)
			spots[n++] = s;
	}
	std::sort(spots.begin(), spots.begin() + n, [](const Spot& a, const Spot& b) { return a.least != b.least ? a.least < b.least : a.k < b.k; });
	int32_t best = -1;               // the turn of the point held; the redirect's own came before them all
	for (int32_t i = 0; i < n && spots[i].least <= bd; ++i) {
		float px = spots[i].x, pz = spots[i].z;
		const TieAnswer a = ask(spots[i].k, px, pz);
		if (!a.reached)
			continue;
		if (a.hasPlace && t.exact) {
			px = a.x;
			pz = a.z;
		}
		const float d = TieGap2(px, pz, t.ux, t.uz);
		if ((d < bd || (d == bd && spots[i].k < best)) && TieGap2(px, pz, t.gx, t.gz) <= (r + t.tolerance) * (r + t.tolerance)) {
			nx = px;
			nz = pz;
			bd = d;
			best = spots[i].k;
		}
	}
}

} // namespace KT1::Core::Orders
