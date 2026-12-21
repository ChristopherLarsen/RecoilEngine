/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/BlastArea.h (DS-000092), engine-free: the cube around a wide blast. Fixture values are invented (DESIGN).

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/BlastArea.h"
#include "Game/KT1/Core/Damage/FireRate.h"

#include <cmath>

using namespace KT1::Core::Damage;

KT1_CASE("HIT-AREA-CUBE", "a wide blast reaches a target on the diagonal from outside its sphere") {
	const float pos[3] = {0, 0, 0}, half[3] = {10, 10, 10};
	// radius 100: the cube reaches 70.7 each way. The box's near corner is at (70, 70, 70), 121 out: outside the sphere
	const float corner[3] = {80, 80, 80};
	KT1_CHECK(BlastCubeTouches(pos, 100.0f, corner, half));
	const float past[3] = {80, 80, 81};      // one axis clear of the cube is enough to miss it
	KT1_CHECK(!BlastCubeTouches(pos, 100.0f, past, half));
	const float straight[3] = {105, 0, 0};   // in the sphere (95 out) but not in the cube: left to the sphere test
	KT1_CHECK(!BlastCubeTouches(pos, 100.0f, straight, half));
	const float mirrored[3] = {-80, 80, -80};
	KT1_CHECK(BlastCubeTouches(pos, 100.0f, mirrored, half));
}

KT1_CASE("HIT-AREA-CUBE-SMALL", "a blast of 3 map units or less has no cube") {
	const float pos[3] = {0, 0, 0}, half[3] = {10, 10, 10}, close[3] = {5, 5, 5};
	KT1_CHECK(!BlastCubeTouches(pos, 24.0f, close, half));
	KT1_CHECK(BlastCubeTouches(pos, 24.5f, close, half));
	KT1_CHECK(BlastGatherRadius(24.0f) == 24.0f);
	KT1_CHECK(BlastGatherBounds(24.0f) == 1.0f);
}

KT1_CASE("HIT-AREA-CUBE-GATHER", "the gather reaches every target the cube takes") {
	const float r = 100.0f, h = 10.0f, bounding = h;   // a sphere target: its upright box corner is past its radius
	const float pos[3] = {0, 0, 0}, half[3] = {h, h, h};
	const float d = r * BLAST_CUBE_HALF + h - 0.01f;
	const float corner[3] = {d, d, d};
	KT1_CHECK(BlastCubeTouches(pos, r, corner, half));
	KT1_CHECK(d * std::sqrt(3.0f) < BlastGatherRadius(r) + bounding * BlastGatherBounds(r));
}

KT1_CASE("HIT-AREA-UPRIGHT", "a turned box is measured by the upright box around it") {
	KT1_CHECK(UprightHalf(1, 0, 0, 30, 5, 10) == 30.0f);
	KT1_CHECK(UprightHalf(0, 0, -1, 30, 5, 10) == 10.0f);   // a quarter turn: the depth faces this axis
	const float s = std::sqrt(0.5f);
	KT1_CHECK(std::fabs(UprightHalf(s, 0, s, 30, 5, 10) - 40.0f * s) < 1e-3f);
}

KT1_CASE("DMG-BLAST-SAME-FRAME", "DS-000161: a target at the rim takes its area hit in the impact call, as one at the centre") {
	const float dist[4] = {5, 30, 47.9f, 48.1f};   // surface distances from a blast of 48 elmos; the last is outside
	float health[4] = {1000, 1000, 1000, 1000};
	for (int i = 0; i < 4; ++i)
		KT1_CHECK(DealBlastHit(dist[i], 48.0f, 1.0f, false, [&](float share) { health[i] -= 450 * share; }) == (i < 3));
	KT1_CHECK_EQ(health[0], 550.0f);
	KT1_CHECK_EQ(health[1], 550.0f);
	KT1_CHECK_EQ(health[2], 550.0f);
	KT1_CHECK_EQ(health[3], 1000.0f);
}

KT1_CASE("DMG-BLAST-SHARE", "the edge effect, the cube's rim and a direct hit keep their share") {
	float share = -1;
	const auto hit = [&](float s) { share = s; };
	KT1_CHECK(DealBlastHit(50.0f, 100.0f, 0.0f, false, hit) && std::fabs(share - 0.5f) < 1e-4f);
	KT1_CHECK(DealBlastHit(0.5f, 100.0f, 0.0f, false, hit) && share == 1.0f);
	KT1_CHECK(DealBlastHit(120.0f, 100.0f, 0.0f, true, hit) && share < 1e-4f);   // taken by the cube: at the rim
	KT1_CHECK(DealBlastHit(120.0f, 100.0f, 1.0f, true, hit) && share == 1.0f);
	KT1_CHECK(DealBlastHit(0.0f, 0.0f, 0.0f, false, hit) && share == 1.0f);      // impact only: no radius
}

KT1_CASE("DMG-RATE-PROJECTILES", "the auto-targeting estimate counts every projectile of a shot and every shot of a firing") {
	KT1_CHECK_EQ(DamagePerSecond(10, 1, 1, 60, 30), 5.0f);
	KT1_CHECK_EQ(DamagePerSecond(10, 1, 4, 60, 30), 20.0f);
	KT1_CHECK_EQ(DamagePerSecond(10, 3, 1, 60, 30), 15.0f);
	KT1_CHECK_EQ(DamagePerSecond(10, 3, 4, 60, 30), 60.0f);
}
