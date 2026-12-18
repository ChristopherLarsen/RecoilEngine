/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ground attack on a structure (HIT-GROUND, defect INT-I1-GROUND). The values are the original's T1 tank shell
// (25 map units/s, DamageRadius 0) and T1 power generator (box 0.6 x 0.85 x 0.6 set 0.25 down) in elmos (1 map unit =
// 8 elmos), with our tank's gravity. A shell with no damage radius does damage only when its step strikes the box
// before the terrain (07-042, the original's earliest hit). Engine-free: the shell steps as CProjectile::Update does
// and is aimed as CCannon::CalcWantedDir aims it.

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "Game/KT1/Core/Projectiles/Ballistic.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

constexpr float SPEED = 272.0f / 30.0f;  // PARITY:HIT-GROUND UEL0201 MuzzleVelocity 25 x 8 elmos (as our def's 272 / s)
constexpr float GRAV = -0.0444444455f;   // DESIGN our tank shell's mygravity, elmos per frame^2
constexpr float MUZZLE = 4.0f;           // PLACEHOLDER the muzzle's height over the ground, about a T1 tank's height

struct Box { float cy, hx, hy, hz; };   // centred on x = z = 0, the generator's position; ground at y = 0
// PARITY:HIT-GROUND UEB1101 box 0.6 x 0.85 x 0.6, CollisionOffsetY -0.25: centre -2 + 3.4 = 1.4 (hit_mid), -2 .. 4.8
constexpr Box GROUNDED = { 1.4f, 2.4f, 3.4f, 2.4f };
constexpr Box FLOATING = { 6.6f, 2.4f, 3.4f, 2.4f };  // the same box about the model's middle: 3.2 .. 10, off the ground
constexpr Box NONE = { -1000.0f, 0.0f, 0.0f, 0.0f };   // no box in reach: the shell meets the terrain

// the smooth solution for the low arc to (dx, dy) as CCannon::CalcWantedDir solves it; out: horizontal, vertical
void Solve(float dx, float dy, bool stepped, float& vh, float& vy) {
	const float vsq = SPEED * SPEED, dsq = dx * dx + dy * dy;
	const float root1 = vsq * vsq + 2.0f * vsq * GRAV * dy - GRAV * GRAV * dx * dx;
	const float vxz = std::sqrt(2.0f * dx * dx * dsq * (vsq + GRAV * dy + std::sqrt(root1))) / (2.0f * dsq);
	float y = vxz * dy / dx - dx * GRAV / (2.0f * vxz);
	if (stepped)
		y = SteppedLaunchVy(y, GRAV);
	const float n = std::sqrt(vxz * vxz + y * y);  // the launch direction is normalised, then scaled by the speed
	vh = vxz / n * SPEED;
	vy = y / n * SPEED;
}

// where along a segment it enters the box: the fraction, or infinity (slab test; the segment may start inside)
float BoxEnter(float x0, float y0, float x1, float y1, const Box& b) {
	float lo = 0.0f, hi = 1.0f;
	const float p0[2] = { x0, y0 - b.cy }, d[2] = { x1 - x0, y1 - y0 }, h[2] = { b.hx, b.hy };
	for (int i = 0; i < 2; ++i) {
		if (std::fabs(d[i]) < 1e-9f) {
			if (std::fabs(p0[i]) > h[i]) return std::numeric_limits<float>::infinity();
			continue;
		}
		float t0 = (-h[i] - p0[i]) / d[i], t1 = (h[i] - p0[i]) / d[i];
		if (t0 > t1) std::swap(t0, t1);
		lo = std::max(lo, t0);
		hi = std::min(hi, t1);
	}
	return (lo <= hi) ? lo : std::numeric_limits<float>::infinity();
}

enum class Hit { Box, Ground };

// a shell fired along -x from (range, MUZZLE) at the generator's ground point (0, 0), stepped frame by frame; the
// earliest hit on each step wins, a tie goes to the terrain (stamped first); landX is where it stopped
Hit Fire(float range, bool stepped, const Box& box, float& landX) {
	float vh, vy;
	Solve(range, -MUZZLE, stepped, vh, vy);
	float x = range, y = MUZZLE;
	for (int f = 0; f < 200; ++f) {
		vy += GRAV;
		const float nx = x - vh, ny = y + vy;
		const float tg = (ny <= 0.0f) ? y / (y - ny) : std::numeric_limits<float>::infinity();
		const float tb = BoxEnter(x, y, nx, ny, box);
		if (tb < tg) { landX = x + (nx - x) * tb; return Hit::Box; }
		if (tg <= 1.0f) { landX = x + (nx - x) * tg; return Hit::Ground; }
		x = nx; y = ny;
	}
	landX = x;
	return Hit::Ground;
}
} // namespace

KT1_CASE("HIT-GROUND-AIM", "HIT-GROUND: a shell aimed at a ground point lands on it, not short of it") {
	for (const float range : { 20.0f, 85.0f, 130.0f, 168.0f }) {  // 168 is our tank's range
		float smooth, stepped;
		Fire(range, false, NONE, smooth);
		Fire(range, true, NONE, stepped);
		KT1_CHECK(std::fabs(stepped) < 0.25f);            // lands within a quarter elmo of the point
		if (range >= 85.0f)
			KT1_CHECK(smooth > 2.0f);                     // the smooth aim fell 2 elmos or more short (INT-I1-GROUND)
	}
}

KT1_CASE("HIT-GROUND-BOX", "HIT-GROUND: a ground attack on a generator's middle strikes its grounded box before the terrain") {
	for (const float range : { 85.0f, 130.0f, 168.0f }) {
		float at;
		KT1_CHECK(Fire(range, true, GROUNDED, at) == Hit::Box);
		KT1_CHECK(std::fabs(at - GROUNDED.hx) < 1e-3f);    // through the near face
		KT1_CHECK(Fire(range, true, FLOATING, at) == Hit::Ground);  // a box off the ground lets the shell under it
		KT1_CHECK(Fire(range, false, GROUNDED, at) == Hit::Ground); // the short landing misses even the grounded box
		KT1_CHECK(at > GROUNDED.hx);
	}
}
